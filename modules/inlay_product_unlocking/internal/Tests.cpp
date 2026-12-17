#include "../Unlocker.h"
#include "../DefaultUI.h"
#include "UnlockerImpl.h"
#include "TokenValidator.h"
#include "OfflineActivationDialog.h"

#include <array>
#include <chrono>
#include <future>
#include <utility>

namespace inlay::internal {
    namespace {
        constexpr std::array<juce::uint8, 19> testSha256DigestInfoPrefix{
            0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
            0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20
        };

        juce::MemoryBlock toTestLittleEndian(const juce::MemoryBlock &bigEndian) {
            juce::MemoryBlock littleEndian(bigEndian.getSize());
            const auto *source = static_cast<const juce::uint8 *>(bigEndian.getData());
            auto *dest = static_cast<juce::uint8 *>(littleEndian.getData());

            for (size_t i = 0; i < bigEndian.getSize(); ++i)
                dest[i] = source[bigEndian.getSize() - 1 - i];

            return littleEndian;
        }

        juce::MemoryBlock toTestBigEndianPadded(const juce::BigInteger &value, size_t sizeInBytes) {
            const auto littleEndian = value.toMemoryBlock();

            if (littleEndian.getSize() > sizeInBytes)
                return {};

            juce::MemoryBlock bigEndian(sizeInBytes, true);
            const auto *source = static_cast<const juce::uint8 *>(littleEndian.getData());
            auto *dest = static_cast<juce::uint8 *>(bigEndian.getData());
            const auto padding = sizeInBytes - littleEndian.getSize();

            for (size_t i = 0; i < littleEndian.getSize(); ++i)
                dest[padding + i] = source[littleEndian.getSize() - 1 - i];

            return bigEndian;
        }

        size_t getTestRSAKeySizeInBytes(const juce::String &publicKey) {
            juce::BigInteger modulus;
            modulus.parseString(publicKey.fromFirstOccurrenceOf(",", false, false), 16);

            return static_cast<size_t>((modulus.getHighestBit() + 8) >> 3);
        }

        juce::MemoryBlock makeRSASHA256Signature(const juce::String &payload,
                                                 const juce::RSAKey &privateKey,
                                                 size_t keySizeInBytes) {
            const auto hash = juce::SHA256(payload.toRawUTF8(), payload.getNumBytesAsUTF8()).getRawData();

            juce::MemoryBlock digestInfo;
            digestInfo.append(testSha256DigestInfoPrefix.data(), testSha256DigestInfoPrefix.size());
            digestInfo.append(hash.getData(), hash.getSize());

            juce::MemoryBlock encodedMessage(keySizeInBytes, true);
            auto *bytes = static_cast<juce::uint8 *>(encodedMessage.getData());
            const auto paddingSize = keySizeInBytes - digestInfo.getSize() - 3;

            bytes[0] = 0x00;
            bytes[1] = 0x01;
            for (size_t i = 0; i < paddingSize; ++i)
                bytes[2 + i] = 0xff;

            bytes[2 + paddingSize] = 0x00;
            encodedMessage.copyFrom(digestInfo.getData(), static_cast<int>(3 + paddingSize), digestInfo.getSize());

            juce::BigInteger signatureValue;
            signatureValue.loadFromMemoryBlock(toTestLittleEndian(encodedMessage));
            privateKey.applyToValue(signatureValue);

            return toTestBigEndianPadded(signatureValue, keySizeInBytes);
        }

        juce::String makeSignedAccessToken(const juce::String &payload,
                                           const juce::RSAKey &privateKey,
                                           const juce::String &publicKey) {
            const auto signature = makeRSASHA256Signature(payload, privateKey, getTestRSAKeySizeInBytes(publicKey));
            return juce::Base64::toBase64(payload.toRawUTF8(), payload.getNumBytesAsUTF8())
                   + "." + juce::Base64::toBase64(signature.getData(), signature.getSize());
        }

        Unlocker::AppUpdate makeTestAppUpdate(juce::String version, juce::String url) {
            Unlocker::AppUpdate appUpdate;
            appUpdate.version = std::move(version);
            appUpdate.url = std::move(url);

            return appUpdate;
        }

        juce::String makeActivationEventJson(juce::int64 time, juce::String instanceID) {
            juce::DynamicObject::Ptr obj = new juce::DynamicObject();
            obj->setProperty("time", time);
            obj->setProperty("instanceID", std::move(instanceID));
            return juce::JSON::toString(juce::var(obj.get()));
        }
    } // namespace

    class UnlockerTests final : public juce::UnitTest {
    public:
        UnlockerTests()
            : juce::UnitTest("Unlocker", "inlay_product_unlocking") {
        }

        void runTest() override {
            runParseAndVerifyAccessTokenPayloadTests();
            runValidateAccessTokenTests();
            runValidateAccessTokenClaimsTests();
            runStatusModelTests();
            runSnapshotTests();
            runStartupStateTests();
            runActivationRetryLogoutStateTests();
            runActivationEventTests();
            runBrowserTests();
            runDeviceIDTests();
            runAppUpdateTests();
            runRequestPrivacyTests();
            runDefaultUITests();
            runOfflineURLTests();
            runAccessInfoTests();
            runOfflineImportTests();
            runOfflineQrTests();
            runApiErrorMessageTests();
        }

    private:
        void runApiErrorMessageTests() {
            beginTest("API errors describe connection failures");
            Api::Result<Api::AuthResponse> result;
            expectEquals(result.toErrMsg(), juce::String("Check your internet connection"));
            result.statusCode = 500;
            result.nokPayload = "server error";
            expectEquals(result.toErrMsg(), juce::String("Status: 500, Body: server error"));
        }

        void runOfflineQrTests() {
            beginTest("Offline QR renders a quiet zone and rejects oversized URLs");
            const auto image = makeOfflineActivationQrImage("https://example.com/appweb/auth/start-offline?meta=dGVzdA%3D%3D");
            expect(image.isValid());
            expectEquals(image.getWidth(), image.getHeight());
            expect(image.getPixelAt(0, 0) == juce::Colours::white);
            expect(!makeOfflineActivationQrImage(juce::String::repeatedString("a", 5000)).isValid());

            beginTest("Offline link follows configuration and activation status");
            Unlocker::Config config;
            config.productId = "test-product-id";
            config.offlineActivationEnabled = true;
            Unlocker enabled(config);
            enabled._impl->setStatus(Unlocker::Status::activationRequired);
            DefaultUI ui(enabled);
            ui.setSize(400, 400);
            juce::Component* link = nullptr;
            juce::Label* separator = nullptr;
            for (auto* child : ui.getChildren())
                if (child->getComponentID() == "inlay-offline-activation") link = child;
                else if (child->getComponentID() == "inlay-offline-separator") separator = dynamic_cast<juce::Label*>(child);
            expect(link != nullptr && link->isVisible());
            expect(separator != nullptr && separator->isVisible());
            if (separator != nullptr) expectEquals(separator->getText(), juce::String("or"));
            if (link != nullptr) {
                if (auto* button = dynamic_cast<juce::TextButton*>(link))
                    expectEquals(button->getButtonText(), juce::String("Activate offline"));
                if (separator != nullptr) expect(separator->getBottom() <= link->getY());
                for (auto* child : ui.getChildren())
                    if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr && button->getButtonText() == "Activate")
                        expect(separator != nullptr && separator->getY() >= button->getBottom());
            }
            beginTest("Offline link opens a modal and Cancel closes it");
            if (auto* button = dynamic_cast<juce::TextButton*>(link)) button->onClick();
            juce::DialogWindow* window = nullptr;
            for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i) {
                auto* candidate = dynamic_cast<juce::DialogWindow*>(juce::TopLevelWindow::getTopLevelWindow(i));
                if (candidate != nullptr && candidate->getName() == "Offline activation") window = candidate;
            }
            expect(window != nullptr && window->isVisible());
            if (window != nullptr) {
                auto* cancel = dynamic_cast<juce::TextButton*>(window->getContentComponent()->findChildWithID("inlay-offline-cancel"));
                expect(cancel != nullptr);
                if (cancel != nullptr) cancel->onClick();
                expect(!window->isVisible());
            }
            enabled._impl->setStatus(Unlocker::Status::unlocked);
            enabled.sendSynchronousChangeMessage();
            expect(link != nullptr && !link->isVisible());
            expect(separator != nullptr && !separator->isVisible());
            config.offlineActivationEnabled = false;
            Unlocker disabled(config);
            disabled._impl->setStatus(Unlocker::Status::activationRequired);
            DefaultUI disabledUI(disabled);
            for (auto* child : disabledUI.getChildren())
                if (child->getComponentID() == "inlay-offline-activation") expect(!child->isVisible());
        }

        void runAccessInfoTests() {
            beginTest("Access info is published with the unlocked status");
            const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
            const juce::ScopeGuard cleanup{[&] { root.deleteRecursively(); }};
            juce::RSAKey publicKey, privateKey;
            const int seeds[] {11, 29, 37, 53};
            juce::RSAKey::createKeyPair(publicKey, privateKey, 512, seeds, juce::numElementsInArray(seeds));
            const auto issued = juce::Time::currentTimeMillis() / 1000 - 60;
            const auto sign = [&](const juce::String& license, int interval) {
                return makeSignedAccessToken(R"({"p":"product","d":"device","u":"user@example.com","i":)"
                    + juce::String(issued) + R"(,"e":)" + juce::String(issued + 3600)
                    + R"(,"r":)" + juce::String(interval) + license + "}", privateKey, publicKey.toString());
            };
            const auto trial = sign(R"(,"lid":"trial-id","ltp":3,"lex":2000000000)", 1);
            const auto perpetual = sign(R"(,"lid":"perpetual-id","ltp":1)", -1);
            const auto term = sign(R"(,"lid":"term-id","ltp":2,"lex":2000000001)", 0);
            Unlocker unlocker("product", publicKey.toString());
            unlocker._impl.reset(new UnlockerImpl(unlocker, "product", publicKey.toString(), root,
                                    "http://127.0.0.1:1", std::make_unique<RecordingBrowser>(), "device", true));
            auto& impl = *unlocker._impl;
            struct Listener final : juce::ChangeListener {
                void changeListenerCallback(juce::ChangeBroadcaster* source) override {
                    info = static_cast<Unlocker*>(source)->getAccessInfo();
                    ++count;
                }
                std::optional<AccessInfo> info;
                int count = 0;
            } listener;
            unlocker.addChangeListener(&listener);
            const juce::ScopeGuard removeListener{[&] { unlocker.removeChangeListener(&listener); }};
            const auto publish = [&](const UnlockerImpl::TaskResult& result) {
                const auto before = listener.count;
                impl.handleTaskResult(result);
                impl.handleUpdateNowIfNeeded();
                unlocker.dispatchPendingMessages();
                expectEquals(listener.count, before + 1);
            };

            expect(!unlocker.getAccessInfo());
            impl.setStatus(Unlocker::Status::unlocking);
            expect(!unlocker.getAccessInfo());
            expect(root.createDirectory().wasOk());
            expect(impl._idTokenFile.replaceWithText("identity"));
            expect(impl._accessTokenFile.replaceWithText(trial));
            publish(impl.runStartupTask());
            if (!listener.info) { expect(false, "Missing trial snapshot"); return; }
            expect(listener.info->licenseType == LicenseType::trial);
            expectEquals(listener.info->licenseID, juce::String("trial-id"));
            expectEquals(listener.info->userEmail, juce::String("user@example.com"));
            expect(listener.info->licenseExpiresAt == juce::Time(2000000000000LL));
            expectEquals(listener.info->expiresAt.toMilliseconds(), (issued + 3600) * 1000);
            expectEquals(listener.info->grantedAt.toMilliseconds(), issued * 1000);
            expectEquals(listener.info->refreshUntil.toMilliseconds(), issued * 1000 + 86410000);
            expect(!listener.info->lastRefreshFailed);

            beginTest("Refresh failures retain access and notify listeners until a fresh token is accepted");
            Api::Result<Api::AuthResponse> response;
            for (const auto status : {0, 503, 200}) {
                response = {};
                response.statusCode = status;
                publish(impl.handleRefreshResponse(response));
                if (!listener.info) { expect(false, "Lost access after a refresh failure"); return; }
                expect(listener.info->lastRefreshFailed);
                expectEquals(listener.info->expiresAt.toMilliseconds(), (issued + 3600) * 1000);
                expect(unlocker.getStatus() == Unlocker::Status::unlocked);

                if (status == 0) {
                    // The same file, or a held lock on an overdue file, cannot clear the failure.
                    impl.handleTaskResult(impl.refreshAccess());
                    expect(unlocker.getAccessInfo()->lastRefreshFailed);
                    expect(impl._accessTokenFile.replaceWithText(term));
                    expect(impl.acquireInstanceLock());
                    impl.handleTaskResult(impl.refreshAccess());
                    expect(unlocker.getAccessInfo()->lastRefreshFailed);
                    expectEquals(unlocker.getAccessInfo()->licenseID, juce::String("trial-id"));
                    expect(impl._accessTokenFile.replaceWithText(perpetual));
                    publish(impl.refreshAccess());
                } else {
                    response.statusCode = 200;
                    response.okPayload = Api::AuthResponse{perpetual, {}, {}};
                    publish(impl.handleRefreshResponse(response));
                }
                if (!listener.info) { expect(false, "Missing perpetual snapshot"); return; }
                expect(listener.info->licenseType == LicenseType::perpetual);
                expectEquals(listener.info->licenseID, juce::String("perpetual-id"));
                expect(!listener.info->licenseExpiresAt);
                expect(listener.info->refreshUntil == juce::Time());
                expect(!listener.info->lastRefreshFailed);
            }

            beginTest("Term licenses with a zero refresh interval");
            response.okPayload = Api::AuthResponse{term, {}, {}};
            publish(impl.handleRefreshResponse(response));
            if (!listener.info) { expect(false, "Missing term snapshot"); return; }
            expect(listener.info->licenseType == LicenseType::term);
            expectEquals(listener.info->licenseID, juce::String("term-id"));
            expect(listener.info->licenseExpiresAt == juce::Time(2000000001000LL));
            expectEquals(listener.info->refreshUntil.toMilliseconds(), issued * 1000 + 10000);

            beginTest("Cancelled refresh and revoked access");
            const auto cancelled = impl.handleRefreshResponse({});
            impl._state.breakCurrentTask.store(true);
            impl.handleTaskResult(cancelled);
            expect(!unlocker.getAccessInfo()->lastRefreshFailed);
            response.statusCode = 422;
            publish(impl.handleRefreshResponse(response));
            expect(!listener.info && unlocker.getStatus() == Unlocker::Status::activationRequired);

            const auto import = [&](const juce::String& token) {
                const auto file = root.getChildFile("activation.json");
                expect(file.replaceWithText(R"({"idToken":"id","accessToken":")" + token + R"("})"));
                expect(impl.prepareOfflineActivation(file));
                publish(impl.runOfflineActivationTask());
            };
            beginTest("Old signed tokens revoke refreshed access and fail offline import");
            import(term);
            const auto oldToken = sign("", 1);
            response.statusCode = 200;
            response.okPayload = Api::AuthResponse{oldToken, {}, {}};
            publish(impl.handleRefreshResponse(response));
            expect(!listener.info && unlocker.getStatus() == Unlocker::Status::activationRequired);
            import(oldToken);
            expect(!listener.info && unlocker.getStatus() == Unlocker::Status::activationRequired);

            beginTest("New activation clears refresh failure and logout clears access info");
            import(trial);
            publish(impl.handleRefreshResponse({}));
            unlocker.logout();
            expect(!unlocker.getAccessInfo());
            import(perpetual);
            expect(listener.info && !listener.info->lastRefreshFailed);
        }

        void runOfflineImportTests() {
            beginTest("Offline import validates and saves a signed token");
            juce::RSAKey publicKey, privateKey;
            const int seeds[] {11, 29, 37, 53};
            juce::RSAKey::createKeyPair(publicKey, privateKey, 512, seeds, juce::numElementsInArray(seeds));
            const auto now = juce::Time::currentTimeMillis() / 1000;
            const auto token = makeSignedAccessToken("{\"p\":\"my-product-id\",\"d\":\"device-2\",\"i\":"
                + juce::String(now - 60) + ",\"e\":" + juce::String(now + 3600)
                + ",\"lid\":\"license\",\"ltp\":1,\"u\":\"user@example.com\",\"r\":-1}", privateKey, publicKey.toString());
            const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
            expect(root.createDirectory().wasOk());
            const auto source = root.getChildFile("activation.json");
            auto object = juce::DynamicObject::Ptr(new juce::DynamicObject());
            object->setProperty("idToken", "identity-fixture");
            object->setProperty("accessToken", token);
            expect(source.replaceWithText(juce::JSON::toString(juce::var(object.get()))));
            juce::ChangeBroadcaster broadcaster;
            UnlockerImpl unlocker(broadcaster, "my-product-id", publicKey.toString(), root.getChildFile("state"),
                                  "http://127.0.0.1:1", std::make_unique<RecordingBrowser>(), "device-2", true);
            unlocker.setStatus(Unlocker::Status::activationRequired);
            expect(unlocker.prepareOfflineActivation(source));
            const auto result = unlocker.runTask(UnlockerImpl::WorkerTask::loadOfflineActivation);
            unlocker.handleTaskResult(result);
            expect(unlocker.getStatus() == Unlocker::Status::unlocked);
            expectEquals(unlocker.getCurrentUser(), juce::String("user@example.com"));
            expectEquals(root.getChildFile("state/id-token").loadFileAsString(), juce::String("identity-fixture"));
            expectEquals(root.getChildFile("state/access-token").loadFileAsString(), token);
            beginTest("Offline import survives local startup");
            UnlockerImpl restarted(broadcaster, "my-product-id", publicKey.toString(), root.getChildFile("state"),
                                   "http://127.0.0.1:1", std::make_unique<RecordingBrowser>(), "device-2", true);
            restarted.handleTaskResult(restarted.runStartupTask());
            expect(restarted.getStatus() == Unlocker::Status::unlocked);
            expectEquals(restarted.getCurrentUser(), juce::String("user@example.com"));
            beginTest("Offline import saves invalid tokens and reports validation failure");
            unlocker.setStatus(Unlocker::Status::activationRequired);
            expect(source.replaceWithText("{\"idToken\":\"x\",\"accessToken\":\"bad\"}"));
            expect(unlocker.prepareOfflineActivation(source));
            unlocker.handleTaskResult(unlocker.runOfflineActivationTask());
            expect(unlocker.getStatus() == Unlocker::Status::activationRequired);
            expect(unlocker.getError().isNotEmpty());
            expectEquals(root.getChildFile("state/access-token").loadFileAsString(), juce::String("bad"));
            beginTest("Offline import rejects malformed files");
            for (const auto* invalid : {"{}", "{\"idToken\":\"a\",\"accessToken\":12}"}) {
                unlocker.setStatus(Unlocker::Status::activationRequired);
                expect(source.replaceWithText(invalid));
                expect(unlocker.prepareOfflineActivation(source));
                unlocker.handleTaskResult(unlocker.runOfflineActivationTask());
                expect(unlocker.getStatus() == Unlocker::Status::activationRequired);
                expectEquals(root.getChildFile("state/access-token").loadFileAsString(), juce::String("bad"));
            }
            beginTest("Offline import is rejected when disabled or unlocking");
            UnlockerImpl disabled(broadcaster, "my-product-id", publicKey.toString(), root.getChildFile("state"),
                                  "http://127.0.0.1:1", std::make_unique<RecordingBrowser>(), "device-2", false);
            disabled.setStatus(Unlocker::Status::activationRequired);
            expect(!disabled.prepareOfflineActivation(source));
            unlocker.setStatus(Unlocker::Status::unlocking);
            expect(!unlocker.prepareOfflineActivation(source));
            beginTest("Offline import supersedes online activation and logout cancels it");
            unlocker.setStatus(Unlocker::Status::activationRequired);
            unlocker._state.currentTask = UnlockerImpl::WorkerTask::startActivation;
            expect(unlocker.prepareOfflineActivation(source));
            expect(unlocker._state.breakCurrentTask.load());
            expect(unlocker._state.pendingTask == UnlockerImpl::WorkerTask::loadOfflineActivation);
            unlocker.handleTaskResult(UnlockerImpl::makeTaskResult(Unlocker::Status::unlocked));
            expect(unlocker.getStatus() == Unlocker::Status::unlocking);
            expect(unlocker._state.pendingTask == UnlockerImpl::WorkerTask::loadOfflineActivation);
            unlocker._state.currentTask = UnlockerImpl::WorkerTask::loadOfflineActivation;
            unlocker.applyLogoutState();
            unlocker.handleTaskResult(UnlockerImpl::makeTaskResult(Unlocker::Status::unlocked));
            expect(unlocker.getStatus() == Unlocker::Status::activationRequired);
            expect(!root.getChildFile("state/access-token").existsAsFile());
            beginTest("Offline import reports storage failures");
            expect(source.replaceWithText(juce::JSON::toString(juce::var(object.get()))));
            const auto blockedDir = root.getChildFile("blocked");
            expect(blockedDir.replaceWithText("file"));
            UnlockerImpl blocked(broadcaster, "my-product-id", publicKey.toString(), blockedDir,
                                 "http://127.0.0.1:1", std::make_unique<RecordingBrowser>(), "device-2", true);
            blocked.setStatus(Unlocker::Status::activationRequired);
            expect(blocked.prepareOfflineActivation(source));
            blocked.handleTaskResult(blocked.runOfflineActivationTask());
            expect(blocked.getStatus() == Unlocker::Status::activationRequired);
            expect(blocked.getError().isNotEmpty());
            beginTest("Offline import runs on the worker");
            UnlockerImpl asyncUnlocker(broadcaster, "my-product-id", publicKey.toString(), root.getChildFile("async"),
                                       "http://127.0.0.1:1", std::make_unique<RecordingBrowser>(), "device-2", true);
            asyncUnlocker.setStatus(Unlocker::Status::activationRequired);
            asyncUnlocker.loadOfflineActivationFile(source);
            const auto deadline = juce::Time::getMillisecondCounter() + 5000;
            while (asyncUnlocker.getStatus() == Unlocker::Status::unlocking
                   && juce::Time::getMillisecondCounter() < deadline)
                juce::Thread::sleep(10);
            expect(asyncUnlocker.getStatus() == Unlocker::Status::unlocked);
            root.deleteRecursively();
        }

        void runOfflineURLTests() {
            beginTest("Two-argument Unlocker uses the production endpoint to renew cached access");
            Unlocker defaultUnlocker("product", {});
            expectEquals(defaultUnlocker._impl->_api->_baseURL, juce::String("https://api.inlay.cloud"));

            beginTest("Offline URL: configuration is opt-in");
            Unlocker legacy("product", {});
            Unlocker::Config config;
            config.productId = "product";
            Unlocker disabled(config);
            expect(!legacy.isOfflineActivationEnabled());
            expect(!disabled.isOfflineActivationEnabled());
            expect(disabled.generateOfflineActivationLink().isEmpty());
            config.offlineActivationEnabled = true;
            Unlocker enabled(config);
            expect(enabled.isOfflineActivationEnabled());
            expect(enabled.generateOfflineActivationLink().startsWith("https://api.inlay.cloud/appweb/auth/start-offline?meta="));
            expect(enabled.getStatus() == Unlocker::Status::undefined);

            beginTest("Offline URL: metadata round-trips through query encoding");
            Api::MetaData meta{"1.0.0", "device-2", "test-os", "my-product-id", "1.2.3",
                               juce::String::fromUTF8("Café ÿa¾"), true, "test-sdk", "instance-1", "Ableton Live"};
            Api api("http://127.0.0.1:9876/", {}, {}, {});
            const auto link = api.makeOfflineActivationURL(meta).toString(true);
            expect(link.startsWith("http://127.0.0.1:9876/appweb/auth/start-offline?meta="));
            const auto encoded = link.fromFirstOccurrenceOf("?meta=", false, false);
            expect(!encoded.containsAnyOf("+/="));
            juce::MemoryOutputStream decoded;
            expect(juce::Base64::convertFromBase64(decoded, juce::URL::removeEscapeChars(encoded)));
            const auto expected = juce::JSON::toString(Api::makeMetaDataVar(meta), juce::JSON::FormatOptions{}.withSpacing(juce::JSON::Spacing::none).withEncoding(juce::JSON::Encoding::utf8));
            expectEquals(decoded.toUTF8(), expected);
            expectEquals(juce::JSON::parse(decoded.toUTF8()).getProperty("hostApp", {}).toString(), juce::String("Ableton Live"));
            juce::ChangeBroadcaster broadcaster;
            UnlockerImpl injected(broadcaster, "my-product-id", {}, juce::File::getCurrentWorkingDirectory(),
                                  "http://127.0.0.1:9876/", std::make_unique<RecordingBrowser>(), "device-2", true);
            const auto injectedURL = injected.generateOfflineActivationLink();
            juce::MemoryOutputStream injectedMeta;
            expect(juce::Base64::convertFromBase64(injectedMeta, juce::URL::removeEscapeChars(
                injectedURL.fromFirstOccurrenceOf("?meta=", false, false))));
            expectEquals(juce::JSON::parse(injectedMeta.toUTF8()).getProperty("deviceId", {}).toString(), juce::String("device-2"));
        }

        class RecordingBrowser final : public Browser {
        public:
            void openURL(juce::URL url) override {
                openedURLs.add(url.toString(true));
            }

            juce::StringArray openedURLs;
        };

        void runSnapshotTests() {
            beginTest("Unlocker Snapshot: captures related fields together");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker.setStatus(Unlocker::Status::unlocked);
                    unlocker._state.errorMessage = "snapshot-error";
                    AccessToken token;
                    token.userEmail = "snapshot@example.com";
                    unlocker._state.validatedAccessToken = token;
                    unlocker._state.appUpdate = makeTestAppUpdate("9.9.9", "https://example.com/update");
                }

                const auto snapshot = unlocker.getSnapshot();
                expect(snapshot.status == Unlocker::Status::unlocked);
                expect(!snapshot.locked);
                expectEquals(snapshot.error, juce::String("snapshot-error"));
                expectEquals(snapshot.currentUser, juce::String("snapshot@example.com"));
                expect(snapshot.appUpdate.has_value());
                if (snapshot.appUpdate.has_value()) {
                    expectEquals(snapshot.appUpdate->version, juce::String("9.9.9"));
                    expectEquals(snapshot.appUpdate->url, juce::String("https://example.com/update"));
                }
            }
        }

        void runBrowserTests() {
            beginTest("Unlocker Browser: opens website URL through injected browser");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                auto browser = std::make_unique<RecordingBrowser>();
                auto *recordingBrowser = browser.get();
                UnlockerImpl unlocker(changeBroadcaster,
                                      "test-product-id",
                                      {},
                                      juce::File::getSpecialLocation(juce::File::tempDirectory),
                                      "https://api.example.com",
                                      std::move(browser));

                unlocker.openWebsite("https://example.com/release-notes");

                expectEquals(recordingBrowser->openedURLs.size(), 1);
                expectEquals(recordingBrowser->openedURLs[0], juce::String("https://example.com/release-notes"));
            }
        }

        void runDeviceIDTests() {
            beginTest("Unlocker device ID: uses the configured test override");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster,
                                      "test-product-id",
                                      {},
                                      juce::File::getSpecialLocation(juce::File::tempDirectory),
                                      "https://api.example.com",
                                      std::make_unique<RecordingBrowser>(),
                                      "configured-device-id");

                expectEquals(unlocker._deviceId, juce::String("configured-device-id"));
            }

            beginTest("Unlocker device ID: falls back to the system ID when override is empty");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster,
                                      "test-product-id",
                                      {},
                                      juce::File::getSpecialLocation(juce::File::tempDirectory),
                                      "https://api.example.com",
                                      std::make_unique<RecordingBrowser>(),
                                      {});

                expectEquals(unlocker._deviceId, juce::SystemStats::getUniqueDeviceID());
            }
        }

        void runActivationEventTests() {
            beginTest("Unlocker Activation Event: parses valid event");
            {
                const auto event = UnlockerImpl::parseActivationEventFromText(
                        makeActivationEventJson(1234, "other-instance"));

                expect(event.has_value());
                if (event.has_value()) {
                    expectEquals(event->time, static_cast<juce::int64>(1234));
                    expectEquals(event->instanceID, juce::String("other-instance"));
                }
            }

            beginTest("Unlocker Activation Event: rejects missing fields");
            {
                expect(!UnlockerImpl::parseActivationEventFromText(R"({"time":1234})").has_value());
                expect(!UnlockerImpl::parseActivationEventFromText(R"({"instanceID":"other-instance"})").has_value());
                expect(!UnlockerImpl::parseActivationEventFromText({}).has_value());
            }

            beginTest("Unlocker Activation Event: watcher starts only while activation is required");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.status = Unlocker::Status::activationRequired;
                }
                unlocker.updateActivationEventWatcher();
                expect(unlocker.isTimerRunning());

                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.status = Unlocker::Status::unlocking;
                }
                unlocker.updateActivationEventWatcher();
                expect(!unlocker.isTimerRunning());
            }

            beginTest("Unlocker Activation Event: writes current instance event");
            {
                const auto inlayDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("inlay-activation-event-write-test")
                        .getChildFile(juce::Uuid().toString());

                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {}, inlayDir);
                expect(inlayDir.createDirectory());

                unlocker.triggerActivationEvent();

                const auto event = UnlockerImpl::parseActivationEventFromText(
                        unlocker._activationEventFile.loadFileAsString());
                expect(event.has_value());
                if (event.has_value()) {
                    expectEquals(event->instanceID, unlocker._instanceID);
                    expect(juce::Time::currentTimeMillis() - event->time < 5000);
                }

                inlayDir.deleteRecursively();
            }

            beginTest("Unlocker Activation Event: ignores self event");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                UnlockerImpl::ActivationEvent event;
                event.time = juce::Time::currentTimeMillis();
                event.instanceID = unlocker._instanceID;
                expect(!unlocker.shouldReactToActivationEvent(event, event.time));
            }

            beginTest("Unlocker Activation Event: ignores stale event");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                const auto now = juce::Time::currentTimeMillis();
                UnlockerImpl::ActivationEvent event;
                event.time = now - 6000;
                event.instanceID = "other-instance";
                expect(!unlocker.shouldReactToActivationEvent(event, now));
            }

            beginTest("Unlocker Activation Event: queues startup for fresh event from another instance");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.status = Unlocker::Status::activationRequired;
                    unlocker._state.errorMessage = "Waiting for activation";
                }

                expect(unlocker.prepareStartupFromActivationEvent());

                expect(unlocker._state.status == Unlocker::Status::unlocking);
                expect(unlocker._state.errorMessage.isEmpty());
                expect(unlocker._state.pendingTask == UnlockerImpl::WorkerTask::startup);
            }
        }

        void runDefaultUITests() {
            beginTest("DefaultUI: uses a translucent high-contrast overlay");
            {
                Unlocker unlocker("test-product-id", {});
                DefaultUI defaultUI(unlocker);

                expect(!defaultUI.isOpaque());
                auto primaryLabelCount = 0;
                auto errorLabelCount = 0;

                for (auto *child : defaultUI.getChildren()) {
                    if (auto *label = dynamic_cast<juce::Label *>(child)) {
                        const auto textColour = label->findColour(juce::Label::textColourId);

                        if (label->getComponentID() == "inlay-primary-message") {
                            ++primaryLabelCount;
                            expect(textColour.getPerceivedBrightness() > 0.8f);
                            expectWithinAbsoluteError(label->getFont().getHeight(), 14.0f, 0.01f);
                            expect(label->getFont().isBold());
                            expect(label->getComponentEffect() != nullptr);
                            expectWithinAbsoluteError(label->getMinimumHorizontalScale(), 1.0f, 0.01f);
                        } else if (label->getComponentID() == "inlay-error-message") {
                            ++errorLabelCount;
                            expect(textColour.getRed() > textColour.getGreen());
                            expectWithinAbsoluteError(label->getFont().getHeight(), 12.0f, 0.01f);
                            expect(label->getComponentEffect() != nullptr);
                            expectWithinAbsoluteError(label->getMinimumHorizontalScale(), 1.0f, 0.01f);
                        }
                    }

                    if (auto *button = dynamic_cast<juce::TextButton *>(child)) {
                        const auto background = button->findColour(juce::TextButton::buttonColourId);
                        const auto text = button->findColour(juce::TextButton::textColourOffId);
                        expect(std::abs(background.getPerceivedBrightness() - text.getPerceivedBrightness()) > 0.5f);
                    }
                }

                expectEquals(primaryLabelCount, 1);
                expectEquals(errorLabelCount, 1);
            }

            beginTest("DefaultUI: keeps labels and stacked buttons inside compact bounds");
            {
                juce::Component background;
                Unlocker unlocker("test-product-id", {});
                DefaultUI defaultUI(unlocker);
                background.setSize(160, 120);
                defaultUI.setBounds(background.getLocalBounds());
                background.addAndMakeVisible(defaultUI);

                for (auto *child : defaultUI.getChildren()) {
                    if (auto *label = dynamic_cast<juce::Label *>(child)) {
                        label->setText(label->getComponentID() == "inlay-error-message"
                                           ? "Unable to connect"
                                           : "Activation required",
                                       juce::dontSendNotification);
                    }
                }

                defaultUI.resized();
                for (auto *child : defaultUI.getChildren()) {
                    if ((child->getComponentID() == "inlay-offline-activation"
                         || child->getComponentID() == "inlay-offline-separator") && !child->isVisible())
                        continue;
                    expect(!child->getBounds().isEmpty());
                    expect(defaultUI.getLocalBounds().contains(child->getBounds()));

                    if (const auto *label = dynamic_cast<juce::Label *>(child))
                        expect(child->getHeight() >= juce::roundToInt(label->getFont().getHeight()));

                    if (dynamic_cast<juce::TextButton *>(child) != nullptr) {
                        expect(child->getWidth() <= 96);
                        expect(child->getHeight() <= 28);
                    }
                }
            }

            beginTest("DefaultUI: intercepts controls marked always-on-top");
            {
                juce::Component background;
                juce::Component control;
                Unlocker unlocker("test-product-id", {});
                DefaultUI defaultUI(unlocker);
                background.setSize(100, 100);
                background.setVisible(true);
                control.setBounds(0, 0, 100, 100);
                defaultUI.setBounds(background.getLocalBounds());
                control.setAlwaysOnTop(true);
                background.addAndMakeVisible(control);
                background.addAndMakeVisible(defaultUI);

                const auto *hitComponent = background.getComponentAt(10, 10);
                expect(hitComponent == &defaultUI || defaultUI.isParentOf(hitComponent));
            }

            beginTest("DefaultUI: locks Activate after a click until the cooldown or an Unlocker update ends");
            {
                Unlocker::Config config;
                config.productId = "test-product-id";
                config.offlineActivationEnabled = true;
                Unlocker unlocker(config);
                unlocker._impl->setStatus(Unlocker::Status::activationRequired);
                DefaultUI ui(unlocker);
                expect(ui._offlineLink.isVisible() && ui._offlineLink.isEnabled());

                ui.beginActivationCooldown();
                expect(!ui._primaryButton.isEnabled());
                expect(ui._offlineLink.isVisible() && !ui._offlineLink.isEnabled());
                expectEquals(ui._messageLabel.getText(), juce::String("Continue activation in browser"));

                // The update startActivation() sends for its own state keeps the lock.
                unlocker.sendSynchronousChangeMessage();
                expect(!ui._primaryButton.isEnabled());
                expect(!ui._offlineLink.isEnabled());

                ui.endActivationCooldown();
                expect(ui._primaryButton.isEnabled());
                expect(ui._offlineLink.isEnabled());
                expectEquals(ui._messageLabel.getText(), juce::String("Activation required"));

                ui.beginActivationCooldown();
                {
                    const juce::ScopedLock lock(unlocker._impl->_stateCriticalSection);
                    unlocker._impl->_state.errorMessage = "Unable to start activation";
                }
                unlocker.sendSynchronousChangeMessage();
                expect(ui._primaryButton.isEnabled());
                expect(ui._offlineLink.isEnabled());
                expect(!ui._activationCooldown.isTimerRunning());
                expectEquals(ui._messageLabel.getText(), juce::String("Activation required"));

                // The worker may set the error before the cooldown begins.
                ui.beginActivationCooldown();
                unlocker.sendSynchronousChangeMessage();
                expect(ui._primaryButton.isEnabled());
                expect(!ui._activationCooldown.isTimerRunning());
            }

            beginTest("DefaultUI: maps update dialog buttons to the intended actions");
            {
                expect(internal::getAppUpdateDialogActionForNativeMessageBoxResult(0)
                       == internal::AppUpdateDialogAction::later);
                expect(internal::getAppUpdateDialogActionForNativeMessageBoxResult(1)
                       == internal::AppUpdateDialogAction::skip);
                expect(internal::getAppUpdateDialogActionForNativeMessageBoxResult(2)
                       == internal::AppUpdateDialogAction::openUpdate);
            }

            beginTest("DefaultUI: update dialog provides a close-only Later action");
            {
                const auto options = internal::createAppUpdateDialogOptions(
                    makeTestAppUpdate("1.2.3", "https://example.com/app.zip"),
                    nullptr);

                expectEquals(options.getNumButtons(), 3);
                expectEquals(options.getButtonText(0), juce::String("Later"));
                expectEquals(options.getButtonText(1), juce::String("Skip"));
                expectEquals(options.getButtonText(2), juce::String("Go to Update"));
            }
        }

        void runActivationRetryLogoutStateTests() {
            beginTest("Unlocker Activation: queues start activation from activation required");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});
                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.status = Unlocker::Status::activationRequired;
                    unlocker._state.errorMessage = "Previous error";
                    unlocker._state.currentTask = UnlockerImpl::WorkerTask::startup;
                }

                expect(unlocker.prepareStartActivation());
                expect(unlocker._state.status == Unlocker::Status::activationRequired);
                expect(unlocker._state.errorMessage.isEmpty());
                expect(unlocker._state.pendingTask == UnlockerImpl::WorkerTask::startActivation);
                expect(unlocker._state.breakCurrentTask);
            }

            beginTest("Unlocker Retry: ignores states without unlocking error");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.status = Unlocker::Status::activationRequired;
                    unlocker._state.errorMessage = "Activation error";
                    unlocker._state.pendingTask = UnlockerImpl::WorkerTask::none;
                }
                expect(!unlocker.prepareRetryUnlocking());
                expect(unlocker._state.pendingTask == UnlockerImpl::WorkerTask::none);
                expectEquals(unlocker._state.errorMessage, juce::String("Activation error"));

                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.status = Unlocker::Status::unlocking;
                    unlocker._state.errorMessage.clear();
                    unlocker._state.pendingTask = UnlockerImpl::WorkerTask::none;
                }
                expect(!unlocker.prepareRetryUnlocking());
                expect(unlocker._state.pendingTask == UnlockerImpl::WorkerTask::none);
                expect(unlocker._state.errorMessage.isEmpty());
            }

            beginTest("Unlocker Retry: clears error and queues startup while unlocking");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});
                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.status = Unlocker::Status::unlocking;
                    unlocker._state.errorMessage = "Unlock failed";
                    unlocker._state.currentTask = UnlockerImpl::WorkerTask::refreshAccessWithDelay;
                }

                expect(unlocker.prepareRetryUnlocking());
                expect(unlocker._state.status == Unlocker::Status::unlocking);
                expect(unlocker._state.errorMessage.isEmpty());
                expect(unlocker._state.pendingTask == UnlockerImpl::WorkerTask::startup);
                expect(unlocker._state.breakCurrentTask);
            }

            beginTest("Unlocker Logout: clears identity and returns to activation required");
            {
                const auto inlayDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("inlay-unlocker-logout-test")
                        .getChildFile(juce::Uuid().toString());

                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {}, inlayDir);
                expect(inlayDir.createDirectory());
                unlocker._idTokenFile.replaceWithText("id-token");
                unlocker._accessTokenFile.replaceWithText("access-token");
                unlocker._appUpdateFile.replaceWithText(R"({"version":"1.2.3","url":"https://example.com/app.zip"})");

                AccessToken token;
                token.userEmail = "user@example.com";

                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._idToken = "id-token";
                    unlocker._state.validatedAccessToken = token;
                    unlocker._state.status = Unlocker::Status::unlocked;
                    unlocker._state.errorMessage = "Old error";
                    unlocker._state.currentTask = UnlockerImpl::WorkerTask::refreshAccessWithDelay;
                    unlocker._state.pendingTask = UnlockerImpl::WorkerTask::startup;
                }

                unlocker.applyLogoutState();

                expect(unlocker._idToken.isEmpty());
                expect(!unlocker._state.validatedAccessToken.has_value());
                expect(unlocker._idTokenFile.loadFileAsString().isEmpty());
                expect(unlocker._accessTokenFile.loadFileAsString().isEmpty());
                expect(unlocker._appUpdateFile.existsAsFile());
                expect(unlocker._state.status == Unlocker::Status::activationRequired);
                expect(unlocker._state.errorMessage.isEmpty());
                expect(unlocker._state.pendingTask == UnlockerImpl::WorkerTask::none);
                expect(unlocker._state.breakCurrentTask);

                inlayDir.deleteRecursively();
            }
        }

        void runAppUpdateTests() {
            beginTest("Api AuthResponse: parses HISE app update");
            {
                const auto response = Api::parseAuthResponse(juce::JSON::parse(
                        R"({"accessToken":"access-token","appUpdate":{"version":"1.2.3","url":"https://example.com/app.zip"}})"));

                expect(response.has_value());
                expect(response->appUpdate.has_value());
                expectEquals(response->appUpdate->version, juce::String("1.2.3"));
                expectEquals(response->appUpdate->url, juce::String("https://example.com/app.zip"));
            }

            beginTest("Api AuthResponse: ignores app update without version");
            {
                const auto response = Api::parseAuthResponse(juce::JSON::parse(
                        R"({"accessToken":"access-token","appUpdate":{"url":"https://example.com/app.zip"}})"));

                expect(response.has_value());
                expect(!response->appUpdate.has_value());
            }

            beginTest("Api AuthResponse: ignores app update without URL");
            {
                const auto response = Api::parseAuthResponse(juce::JSON::parse(
                        R"({"accessToken":"access-token","appUpdate":{"version":"1.2.3"}})"));

                expect(response.has_value());
                expect(!response->appUpdate.has_value());
            }

            beginTest("Unlocker AppUpdate: hides skipped same version");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});
                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.appUpdate = makeTestAppUpdate("1.2.3", "https://example.com/app.zip");
                    unlocker._state.skippedAppUpdateVersion = "1.2.3";
                }

                expect(!unlocker.getAppUpdate().has_value());
            }

            beginTest("Unlocker AppUpdate: shows update when skipped version differs");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});
                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.appUpdate = makeTestAppUpdate("1.2.3", "https://example.com/app.zip");
                    unlocker._state.skippedAppUpdateVersion = "1.2.2";
                }

                const auto appUpdate = unlocker.getAppUpdate();
                expect(appUpdate.has_value());
                expectEquals(appUpdate->version, juce::String("1.2.3"));
                expectEquals(appUpdate->url, juce::String("https://example.com/app.zip"));
            }
        }

        void runRequestPrivacyTests()
        {
            beginTest("Api complete auth: does not transmit system statistics or Inlay storage path");
            {
                Api::MetaData metaData;
                metaData.moduleVersion = "module-version";
                metaData.deviceId = "device-id";
                metaData.os = "operating-system";
                metaData.productId = "product-id";
                metaData.productVersion = "product-version";
                metaData.productName = "product-name";
                metaData.isPlugin = true;
                metaData.instanceId = "instance-id";

                const auto body = Api::makeMetaDataVar(metaData);
                const auto* bodyObject = body.getDynamicObject();

                expect(bodyObject != nullptr);
                if (bodyObject != nullptr)
                {
                    expectEquals(bodyObject->getProperty("productId").toString(), juce::String("product-id"));
                    expect(!bodyObject->hasProperty("systemStats"));
                    expect(!bodyObject->hasProperty("inlayDir"));
                    expect(!bodyObject->hasProperty("hostApp"));
                }

                beginTest("Api metadata: transmits the host application for plugins only");
                metaData.hostApp = "Ableton Live";
                expectEquals(Api::makeMetaDataVar(metaData).getProperty("hostApp", {}).toString(), metaData.hostApp);
                metaData.isPlugin = false;
                expect(!Api::makeMetaDataVar(metaData).hasProperty("hostApp"));
            }

            beginTest("Api metadata: transmits JUCE SDK version");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                const auto body = Api::makeMetaDataVar(unlocker.getMeta());
                const auto* bodyObject = body.getDynamicObject();

                expect(bodyObject != nullptr);
                if (bodyObject != nullptr)
                    expectEquals(bodyObject->getProperty("sdkVersion").toString(),
                                 juce::SystemStats::getJUCEVersion());
            }
        }

        void runStatusModelTests() {
            static constexpr int publicStatusCount = 4;

            beginTest("Unlocker Status: public statuses are stable");
            {
                expect(static_cast<int>(Unlocker::Status::undefined) >= 0);
                expect(static_cast<int>(Unlocker::Status::activationRequired) >= 0);
                expect(static_cast<int>(Unlocker::Status::unlocking) >= 0);
                expect(static_cast<int>(Unlocker::Status::unlocked) >= 0);
                expectEquals(publicStatusCount, 4);
            }

            beginTest("Unlocker Status: isLocked does not wait for the state lock");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                unlocker.handleTaskResult(UnlockerImpl::makeTaskResult(Unlocker::Status::unlocked));

                std::future<bool> result;
                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    result = std::async(std::launch::async, [&unlocker] {
                        return unlocker.isLocked();
                    });

                    expect(result.wait_for(std::chrono::milliseconds(50)) == std::future_status::ready);
                }

                expect(!result.get());

                unlocker.handleTaskResult(UnlockerImpl::makeTaskResult(Unlocker::Status::activationRequired));
                expect(unlocker.isLocked());
            }
        }

        void runStartupStateTests() {
            beginTest("Unlocker Startup: default state is inert until startup");
            {
                UnlockerImpl::State state;

                expect(state.status == Unlocker::Status::undefined);
                expect(state.pendingTask == UnlockerImpl::WorkerTask::none);
                expect(state.currentTask == UnlockerImpl::WorkerTask::none);
            }

            beginTest("Unlocker Startup: constructor does not start worker thread");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                expect(unlocker.getStatus() == Unlocker::Status::undefined);
                expect(!unlocker.isThreadRunning());
            }

            beginTest("Unlocker Startup: constructor does not create storage directory");
            {
                const auto inlayDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("inlay-unlocker-constructor-test")
                        .getChildFile(juce::Uuid().toString());

                expect(!inlayDir.exists());

                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {}, inlayDir);

                expect(!inlayDir.exists());
                expect(unlocker._inlayDir == inlayDir);
            }
        }

        void runParseAndVerifyAccessTokenPayloadTests() {
            struct TestCase {
                const char *name;
                const char *publicKey;
                const char *token;
                const char *expectedPayload;
            };

            static constexpr TestCase testCases[]{
                {
                    "fixture mutation",
                    "10001,dac1806e0ff8a533b6f9d8176c7c8f764b5b617152e6ddbd0772be130bc246bdf2521e475553edb0e206a4a958b1f003e8b7eee606257e52bb5c285626cb6461f015d4dacb84286c2824698a47e0fec6fed187288590140b9ded672b5aae8e31d96aba99e9282b744914735eb59c7119aa45849cb09dd7b42a7fd44c6867c90eaea637c30de5e6042d89f5c91b3eed77e5f47ce43cc1c9d8c612247e020390b3c6234051c4c320b69430141c714c9312e1f22d7dcc0dd1ddf348a2ca34551de0818d319f65908a47259cd0a842adcbf92861f1f76fc3fa255159cd3d729b0b46e24cfe7e212630535e14d9e6db5a921629793d5da03a9fcfb0fde51615cb5a29",
                    "eyJwIjoicHJvZF8xMjMiLCJkIjoiZGV2XzQ1NiIsImUiOjE3MTIzNDU2NzgsImkiOjE3MTIzNDEyMzR9.UGkqC+qbMOHMUEf8twAKERwugMee8RuRqEdWHkZTxH0hEhjE+AHn/czL9DTUVnNmBVACTVBD8q6GswdMhmgy8EgWXVaXSwRi21TEGu/j7iVt7aIhODlHtptX0oFtDuP+sgk5eCEJ1KnRxorz7Dvu3f+q1Lb01K072bENv0nqgKz37qLe2smxE7F6AeW+BYVZ/Yn43rYBggoOS5awlOK1IKll9v1E7l0hmbdKQKmbSZMMueNE8yxDRyHvvdn0fQ1MTPBHydHLLgE9hMl8ZZ+G6pF9DbNzZVihPuB4TnPoEu8qhpmYuxLArm1CTN/ao+tWL9UwMyW3+J97r4STDT/tZg==",
                    "{\"p\":\"prod_123\",\"d\":\"dev_456\",\"e\":1712345678,\"i\":1712341234}"
                },
                {
                    "zero mutation",
                    "10001,bfbebb6ec558760640be1ee9f63d7d0b272e210dc238ebc76299f70bf64054eaaad3c6d74e88b6a2f0ce0efe0d86e19e1d23a7a93c6eab3db8e7f3f773d0da26278a2aaa3aa4b3694f2627589709e490302015639eb7ddea49473e4bbc0b8ffa6fbca40a9899b6bad4d376ec055527c7fa7e70930a171f3c108dcaf38ae55162904ccab6ac2dee425f839919353b73682cad51fad1ff96d06e1776a681e420b6898125b3c3740d0c60bbacae51281f8738316c39ad7ae61c6949fcdac56d83233ffdce3e8633e479352d7f06f9248801faac87d5925fa946d51c707c36e7031b306685201bd5a863c49e349aefba1174609c5e4410f8a998b73834687ef92a09",
                    "eyJwIjoiTUREMEZFMkYyMSIsImQiOiJKU0tESktTSiIsImUiOjE3MTI0NDAwMDAsImkiOjE3MTI0NDExMTF9.Azfu2bcgmXkVXOplXZOnFGYI+NW6Y+jHcY7H7YtY7teIYTPy+6mkXTjEnn36d1cTNiUudXLB98H/grCGT3+rqoC2mTvXWnlff8D8SXuV/I0i6pMQMqAJiU4znSzMqL6OQtl/9jxPIYINu5KFiWhzfmjMoNILyY4b6wIdOlfjbfx/yKBzWltlveBQlug8vroUYHeAXWcTbUOthoAVvOVzXl4oeVzTDGbMzhxm1gGOY0cIN3/AtvKfGYUXjnxHtPGPdhQGZSDlyBnrh88UYkoftWiDkmcozLKZ0hFghNDzpROsyDWwziv8FHESJlJcuECK34Z52hPcmP8L6GG5SYLlbA==",
                    "{\"p\":\"MDD0FE2F21\",\"d\":\"JSKDJKSJ\",\"e\":1712440000,\"i\":1712441111}"
                },
                {
                    "slash mutation",
                    "10001,9a8ba4dfe6857336d8e9c79acb2d17cda4f7442cd8eb5d670c30cdd6c01587a4e8190fe8713c829782cffd20fb12408149fac64e3b3d177ae9876674dbbb1b5f5d51cbf700690075d05a919b15fdb0735aa517e26cf9b994347b58cd0cd5634089c1e0eafc67a40b7bf064b4b49becb67f5749908ee303d0f16c17637d5c13da9fee82de1c73e2226536e5bb99ba7f39d42d58862b22bbe471ad472c6bbd946258d35d859a539da7ec7bf6fee56c59af56ec6f0c66716f502d1db49c2ccf85c9cd8333abb5de08c866e98d20a244252db832f666cbe8040a5a6cdec30f49b5da9b3200f59089b7c0e39a1d6d8f724aca74bab2b4d750c830694c585124976919",
                    "eyJwIjoiTUREMEFBQUYyMSIsImQiOiJKU0tESktTSiIsImUiOjE3MTI0NDAwMDAsImkiOjE3MTI0NDExMTF9.DTEbmxKMMSHybTBC718/VuzZ9NzsK4D0J77KmgN8iXdbEBNvxGd5JyTKRxImbq86v+oIEWlPFvjxc2vWSxxvPRwmrp3alqavJPiyZorclvZxPF/C72JHYI30oVJ4VUXwD1ElABDLV28Hb6y3tpB0blzWcLmsBED6RNq7+DkvAUeHCRIDti+lXeHeOklhAPsZVIKF6tdkU57EDr9qOz3YfoeAAWg/K4aIYNeZjsPWgXUv+VYhrKlCR4vBXEo4qJ6Xb2zeswSGt/xsZxnhNfG3XSuBIcHAJPXw9KFh82UYz7gX70HpkUgluLmFFrDY7JkNZOLWzS3av5280/XkAiBbxg==",
                    "{\"p\":\"MDD0AAAF21\",\"d\":\"JSKDJKSJ\",\"e\":1712440000,\"i\":1712441111}"
                },
                {
                    "incrementing mutation",
                    "10001,d00939d757247c6b9eda3b3c6f917bee54d59f0851947c9ddfa7391d7811fb64d85dbb70fa8380f5c50a6cb7b9d5ac1c7da6ea4701ef74d2ca5faefc08eacf82914179961d668cd18020f2f5c7bbba369a725afd29dd42b527b771d97fdfcdf39851a4d0df267aae2d6a08ac39309b8ebab8579b93a859dd857e034333b3491c18b49a4c73e77d793d29ba85e99041e3730949084483cc8fe0658a0d9c527e6020614fa62274680a4e69515e2cc0a30e7e8a1c6f25881c01ee76fb1b4f9e74cd80e2dcda874b06dcc6f9573af30e10a7765b9a5865486a5865743fdeca606e5c30a5a7269637e11944c53053b36396bf377deabe19dfa762a8900a1d5bc5afe9",
                    "eyJwIjoiTUREMEFBQUYyMSIsImQiOiJkZXZpY2UtMiIsImUiOjE3MTI0NDAwMDAsImkiOjE3MTI0NDExMTJ9.cubmamiAFCnAV3VUyIa5hZM4jX+YyqSlY33Tihfxlzzl5Q7d4YnXUHZLZGOK8CB+vX9Ax0Wxj2WZhR97nUeyC7CuLiM6xm8IZc8YKgW6WgoYYB0ZB4sEtV+ATy+KaafsNY11bLY9A3rTVImGS1mtURaeUYNPzh3Mma6BLf69eQS7Y0TnKF9k4+X02ZostQuvsXRyIL2C5wIJv4hh5SExQAV0sLyTCI7ABuBKo4Wvn7xmDnJ/tAIQLoLWS2XXkGZpWwX3/LzYQjoaRMwFO16BVSswr+BqPuRgu8swu0yXOiPN9CdYbpmWzZADqYqPCryi2ZGiz/LdDgZC0FbnGXn23Q==",
                    "{\"p\":\"MDD0AAAF21\",\"d\":\"device-2\",\"e\":1712440000,\"i\":1712441112}"
                },
                {
                    "totally valid key",
                    "10001,d00939d757247c6b9eda3b3c6f917bee54d59f0851947c9ddfa7391d7811fb64d85dbb70fa8380f5c50a6cb7b9d5ac1c7da6ea4701ef74d2ca5faefc08eacf82914179961d668cd18020f2f5c7bbba369a725afd29dd42b527b771d97fdfcdf39851a4d0df267aae2d6a08ac39309b8ebab8579b93a859dd857e034333b3491c18b49a4c73e77d793d29ba85e99041e3730949084483cc8fe0658a0d9c527e6020614fa62274680a4e69515e2cc0a30e7e8a1c6f25881c01ee76fb1b4f9e74cd80e2dcda874b06dcc6f9573af30e10a7765b9a5865486a5865743fdeca606e5c30a5a7269637e11944c53053b36396bf377deabe19dfa762a8900a1d5bc5afe9",
                    "eyJwIjoiTUREMEFBQUYyMSIsImQiOiJkZXZpY2UtMiIsImUiOjE4NzUzMTYyMDcsImkiOjE3NzUzMTYyMDd9.Gh50f7rLh6Y2mygMO9aguCLNOcoVuJOU4ux0EipGVzVtnqoJa+AlxYA43zEXBSygT4KuG3OWsXCtyMc+HCqHicRyHw9UqqXRH+qV/8oDe8r+OMONndZk/4uWKcEzrwYvsU7mbPCOKKijP4amMj70ieEcjVfvyyuRSJ3n7eSV7ubXPFrEmrq1QF9zMuQxLewO+7ZmF0O2BXuRfS2RK/6EnOhkN8+i63zz7WN1HaDsikBGiZgZR9L9WXr4fGJdvRhlKwVze5OL5lm/J+6NJHSGY7eam6WWQJhvR+AU3a+SA7IUuW6oS5VMKlE6Vt9215FX4MAGsReca21WyMwEJAqkcA==",
                    "{\"p\":\"MDD0AAAF21\",\"d\":\"device-2\",\"e\":1875316207,\"i\":1775316207}"
                }
            };

            for (const auto &testCase: testCases) {
                beginTest(juce::String("parseAndVerifyAccessTokenPayload: ") + testCase.name);
                {
                    const auto payload = parseAndVerifyAccessTokenPayload(testCase.token, testCase.publicKey);
                    expect(payload.has_value());
                    expectEquals(*payload, juce::String(testCase.expectedPayload));
                }

                beginTest(
                    juce::String("parseAndVerifyAccessTokenPayload: rejects tampered signature for ") + testCase.name);
                {
                    const auto token = juce::String(testCase.token);
                    const auto separatorIndex = token.indexOfChar('.');
                    auto signature = token.substring(separatorIndex + 1);

                    if (signature[0] == 'A')
                        signature = "B" + signature.substring(1);
                    else
                        signature = "A" + signature.substring(1);

                    const auto tampered = token.substring(0, separatorIndex + 1) + signature;
                    expect(!parseAndVerifyAccessTokenPayload(tampered, testCase.publicKey).has_value());
                }
            }
        }

        void runValidateAccessTokenTests() {
            juce::RSAKey publicKey;
            juce::RSAKey privateKey;
            const int randomSeeds[] { 11, 29, 37, 53 };
            juce::RSAKey::createKeyPair(publicKey, privateKey, 512, randomSeeds, juce::numElementsInArray(randomSeeds));

            const auto publicKeyText = publicKey.toString();
            const auto issuedAtSeconds = juce::Time::currentTimeMillis() / 1000 - 60;
            const auto expiresAtSeconds = issuedAtSeconds + 3600;
            const auto fixtureToken = makeSignedAccessToken(
                "{\"p\":\"my-product-id\",\"d\":\"device-2\",\"e\":" + juce::String(expiresAtSeconds)
                + ",\"i\":" + juce::String(issuedAtSeconds) + ",\"lid\":\"license\",\"ltp\":1,\"u\":\"user@example.com\"}",
                privateKey,
                publicKeyText);

            TokenValidator tokenValidator("my-product-id", publicKeyText, "device-2");

            beginTest("validateAccessToken: valid signed token");
            {
                const auto token = tokenValidator.validateAccessToken(fixtureToken);
                expect(token.has_value());
                if (token.has_value()) {
                    expectEquals(token->productId, juce::String("my-product-id"));
                    expectEquals(token->deviceId, juce::String("device-2"));
                    expectEquals(token->userEmail, juce::String("user@example.com"));
                }
            }

            beginTest("validateAccessToken: rejects product id suffix match");
            {
                TokenValidator suffixTokenValidator("other-my-product-id", publicKeyText, "device-2");

                expect(!suffixTokenValidator.validateAccessToken(fixtureToken).has_value());
            }

            beginTest("validateAccessToken: rejects payload/signature mismatch");
            {
                const juce::String tamperedToken =
                        juce::Base64::toBase64("{\"p\":\"my-product-id\",\"d\":\"device-2\",\"e\":"
                                               + juce::String(expiresAtSeconds + 1)
                                               + ",\"i\":" + juce::String(issuedAtSeconds)
                                               + ",\"lid\":\"license\",\"ltp\":1,\"u\":\"user@example.com\"}")
                        + "." + fixtureToken.fromFirstOccurrenceOf(".", false, false);

                expect(!tokenValidator.validateAccessToken(tamperedToken).has_value());
            }

            beginTest("validateAccessToken: rejects invalid signature encoding");
            {
                const auto invalidSignatureToken =
                        juce::String(fixtureToken).upToFirstOccurrenceOf(".", false, false) + ".not-base64!";
                expect(!tokenValidator.validateAccessToken(invalidSignatureToken).has_value());
            }

            beginTest("validateAccessToken: rejects malformed token format");
            {
                expect(!tokenValidator.validateAccessToken("missing-separator").has_value());
                expect(!tokenValidator.validateAccessToken("a.b.c").has_value());
            }
        }

        void runValidateAccessTokenClaimsTests() {
            auto now = juce::Time::currentTimeMillis();
            const juce::Time issuedAt(now - 60 * 1000);
            const juce::Time expiresAt(now + 60 * 1000);
            juce::String deviceId = "my-device-id";

            TokenValidator tokenValidator("my-test-product-id", {}, deviceId);

            beginTest("validateAccessTokenClaims: all valid");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId;
                token.userEmail = "user@example.com";
                token.issuedAt = issuedAt;
                token.expiresAt = expiresAt;
                expect(tokenValidator.validateAccessTokenClaims(token));
            }

            beginTest("validateAccessTokenClaims: keeps user email when present");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId;
                token.issuedAt = issuedAt;
                token.expiresAt = expiresAt;
                token.userEmail = "user@example.com";

                expect(tokenValidator.validateAccessTokenClaims(token));
                expectEquals(token.userEmail, juce::String("user@example.com"));
            }

            beginTest("Access tokens require typed license claims");
            const juce::String baseClaims = R"({"p":"product","d":"device","e":9999999999,"i":1,"u":"user")";
            for (const auto* invalid : {"", R"(,"ltp":1)", R"(,"lid":"", "ltp":1)", R"(,"lid":1,"ltp":1)",
                                        R"(,"lid":"L")", R"(,"lid":"L","ltp":0)", R"(,"lid":"L","ltp":4)",
                                        R"(,"lid":"L","ltp":"1")", R"(,"lid":"L","ltp":true)", R"(,"lid":"L","ltp":1.5)",
                                        R"(,"lid":"L","ltp":2)", R"(,"lid":"L","ltp":3)", R"(,"lid":"L","ltp":1,"lex":null)",
                                        R"(,"lid":"L","ltp":2,"lex":"123")", R"(,"lid":"L","ltp":3,"lex":false)"}) {
                expect(!tokenValidator.makeAccessTokenFromJSON(baseClaims + invalid + "}").has_value(),
                       juce::String("Accepted invalid license claims: ") + invalid);
            }

            beginTest("Perpetual tokens preserve an explicit license expiration");
            const auto datedPerpetual = tokenValidator.makeAccessTokenFromJSON(
                baseClaims + R"(,"lid":"L","ltp":1,"lex":1900000000})");
            expect(datedPerpetual && datedPerpetual->licenseExpiresAt == juce::Time(1900000000000LL));

            beginTest("makeAccessTokenFromJSON: parses user email claim");
            {
                const auto token = tokenValidator.makeAccessTokenFromJSON(
                        R"({"lid":"license","ltp":1,"p":"my-test-product-id","d":"my-device-id","e":9999999999,"i":1,"u":"user@example.com"})");

                expect(token.has_value());
                expectEquals(token->productId, juce::String("my-test-product-id"));
                expectEquals(token->deviceId, deviceId);
                expectEquals(token->userEmail, juce::String("user@example.com"));
            }

            beginTest("makeAccessTokenFromJSON: keeps user email empty when claim is absent");
            {
                const auto token = tokenValidator.makeAccessTokenFromJSON(
                        R"({"lid":"license","ltp":1,"p":"my-test-product-id","d":"my-device-id","e":9999999999,"i":1})");

                expect(token.has_value());
                expectEquals(token->productId, juce::String("my-test-product-id"));
                expectEquals(token->deviceId, deviceId);
                expect(token->userEmail.isEmpty());
            }

            beginTest("Unlocker Current User: returns validated access token email");
            {
                juce::ChangeBroadcaster changeBroadcaster;
                UnlockerImpl unlocker(changeBroadcaster, "test-product-id", {});

                expect(unlocker.getCurrentUser().isEmpty());

                AccessToken token;
                token.userEmail = "user@example.com";

                {
                    const juce::ScopedLock lock(unlocker._stateCriticalSection);
                    unlocker._state.validatedAccessToken = token;
                }

                expectEquals(unlocker.getCurrentUser(), juce::String("user@example.com"));
            }

            beginTest("makeAccessTokenFromJSON: parses refresh interval claim");
            {
                const auto token = tokenValidator.makeAccessTokenFromJSON(
                        R"({"lid":"license","ltp":1,"p":"my-test-product-id","d":"my-device-id","e":9999999999,"i":1,"r":3})");
                const auto neverRefreshToken = tokenValidator.makeAccessTokenFromJSON(
                        R"({"lid":"license","ltp":1,"p":"my-test-product-id","d":"my-device-id","e":9999999999,"i":1,"r":-1})");

                expect(token.has_value());
                expectEquals(token->refreshIntervalDays, juce::int64{3});
                expect(neverRefreshToken.has_value());
                expectEquals(neverRefreshToken->refreshIntervalDays, juce::int64{-1});
            }

            beginTest("makeAccessTokenFromJSON: defaults missing refresh interval to one day");
            {
                const auto token = tokenValidator.makeAccessTokenFromJSON(
                        R"({"lid":"license","ltp":1,"p":"my-test-product-id","d":"my-device-id","e":9999999999,"i":1})");

                expect(token.has_value());
                expectEquals(token->refreshIntervalDays, juce::int64{1});
            }

            beginTest("makeAccessTokenFromJSON: defaults invalid refresh intervals to one day");
            {
                const juce::StringArray invalidClaims{
                        R"("r":-2)",
                        R"("r":1.5)",
                        R"("r":"2")",
                        R"("r":null)",
                        R"("r":true)"
                };

                for (const auto &invalidClaim : invalidClaims) {
                    const auto token = tokenValidator.makeAccessTokenFromJSON(
                            R"({"lid":"license","ltp":1,"p":"my-test-product-id","d":"my-device-id","e":9999999999,"i":1,)"
                            + invalidClaim + "}");

                    expect(token.has_value());
                    expectEquals(token->refreshIntervalDays, juce::int64{1});
                }
            }

            beginTest("AccessToken: refreshes after configured interval");
            {
                AccessToken recentToken;
                recentToken.issuedAt = juce::Time(now - 47LL * 3600 * 1000);
                recentToken.refreshIntervalDays = 2;

                AccessToken oldToken;
                oldToken.issuedAt = juce::Time(now - 49LL * 3600 * 1000);
                oldToken.refreshIntervalDays = 2;

                expect(!recentToken.shouldRefresh());
                expect(oldToken.shouldRefresh());
            }

            beginTest("AccessToken: minus one never refreshes");
            {
                AccessToken token;
                token.issuedAt = juce::Time(1);
                token.refreshIntervalDays = -1;

                expect(!token.shouldRefresh());
            }

            beginTest("AccessToken: zero refreshes a token with positive age");
            {
                AccessToken token;
                token.issuedAt = juce::Time(now - 1);
                token.refreshIntervalDays = 0;

                expect(token.shouldRefresh());
            }

            beginTest("validateAccessTokenClaims: invalid device id");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId + "+extra";
                token.userEmail = "user@example.com";
                token.issuedAt = issuedAt;
                token.expiresAt = expiresAt;
                expect(!tokenValidator.validateAccessTokenClaims(token));
            }

            beginTest("validateAccessTokenClaims: expired");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId;
                token.userEmail = "user@example.com";
                token.issuedAt = issuedAt;
                token.expiresAt = juce::Time(now - 1);
                expect(!tokenValidator.validateAccessTokenClaims(token));
            }

            beginTest("validateAccessTokenClaims: tolerates a slightly slow clock");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId;
                token.userEmail = "user@example.com";
                token.issuedAt = juce::Time::getCurrentTime() + juce::RelativeTime::seconds(59);
                token.expiresAt = expiresAt;
                bool clockSkew = false;
                expect(tokenValidator.validateAccessTokenClaims(token, &clockSkew));
                expect(!clockSkew);

                token.expiresAt = juce::Time::getCurrentTime() - juce::RelativeTime::milliseconds(1);
                expect(!tokenValidator.validateAccessTokenClaims(token, &clockSkew));
                expect(!clockSkew);
            }

            beginTest("validateAccessTokenClaims: issued in future");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId;
                token.userEmail = "user@example.com";
                token.issuedAt = juce::Time::getCurrentTime() + juce::RelativeTime::seconds(65);
                token.expiresAt = expiresAt;
                bool clockSkew = false;
                expect(!tokenValidator.validateAccessTokenClaims(token, &clockSkew));
                expect(clockSkew);
            }

            beginTest("validateAccessTokenClaims: product id suffix does not match");
            {
                AccessToken token;
                token.productId = "-test-product-id";
                token.deviceId = deviceId;
                token.userEmail = "user@example.com";
                token.issuedAt = issuedAt;
                token.expiresAt = expiresAt;
                expect(!tokenValidator.validateAccessTokenClaims(token));
            }

            beginTest("validateAccessTokenClaims: missing product id");
            {
                AccessToken token;
                token.deviceId = deviceId;
                token.userEmail = "user@example.com";
                token.issuedAt = issuedAt;
                token.expiresAt = expiresAt;
                expect(!tokenValidator.validateAccessTokenClaims(token));
            }

            beginTest("validateAccessTokenClaims: missing device id");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.userEmail = "user@example.com";
                token.issuedAt = issuedAt;
                token.expiresAt = expiresAt;
                expect(!tokenValidator.validateAccessTokenClaims(token));
            }

            beginTest("validateAccessTokenClaims: missing user email");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId;
                token.issuedAt = issuedAt;
                token.expiresAt = expiresAt;
                expect(!tokenValidator.validateAccessTokenClaims(token));
            }

            beginTest("validateAccessTokenClaims: missing expiration");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId;
                token.userEmail = "user@example.com";
                token.issuedAt = issuedAt;
                expect(!tokenValidator.validateAccessTokenClaims(token));
            }

            beginTest("validateAccessTokenClaims: missing issued at");
            {
                AccessToken token;
                token.productId = "my-test-product-id";
                token.deviceId = deviceId;
                token.userEmail = "user@example.com";
                token.expiresAt = expiresAt;
                expect(!tokenValidator.validateAccessTokenClaims(token));
            }
        }
    };

    static UnlockerTests unlockerTests;
} // namespace inlay::internal
