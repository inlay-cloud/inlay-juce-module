#include "DefaultUI.h"
#include "internal/OfflineActivationDialog.h"

#include <cmath>

namespace inlay {
    namespace {
        constexpr auto backdropScale = 0.25f;
        constexpr auto backdropBlurRadius = 2.6f;
        constexpr auto backdropBlurKernelSize = 7;
        constexpr auto backdropRefreshIntervalMs = 100;
        constexpr auto activationCooldownMs = 10000;
        constexpr auto buttonHeight = 28;
        constexpr auto buttonWidth = 96;
        constexpr auto offlineButtonWidth = 140;
        constexpr auto buttonGap = 8;
        constexpr auto textGap = 4;
        constexpr auto controlsGap = 10;
        constexpr auto horizontalButtonGap = 8;
        constexpr auto minimumHorizontalButtonLayoutWidth = 232;

        const auto overlayColour = juce::Colour::fromRGBA(7, 9, 13, 122);
        const auto labelColour = juce::Colour::fromRGB(245, 247, 250);
        const auto errorColour = juce::Colour::fromRGB(255, 190, 184);
        const auto primaryButtonColour = juce::Colour::fromRGB(58, 68, 78);
        const auto primaryButtonTextColour = juce::Colour::fromRGB(248, 249, 251);
        const auto secondaryButtonColour = juce::Colour::fromRGB(37, 44, 51);
        const auto secondaryButtonTextColour = juce::Colour::fromRGB(248, 249, 251);

        int getButtonAreaHeight(const int width, const bool hasTwoButtons) {
            return hasTwoButtons && width < minimumHorizontalButtonLayoutWidth
                       ? buttonHeight * 2 + buttonGap
                       : buttonHeight;
        }

        int getPreferredLabelHeight(const juce::Label &label, const int width) {
            if (label.getText().isEmpty() || width <= 0)
                return 0;

            juce::AttributedString attributedText;
            attributedText.setJustification(label.getJustificationType());
            attributedText.append(label.getText(),
                                  label.getFont(),
                                  label.findColour(juce::Label::textColourId));

            juce::TextLayout layout;
            layout.createLayout(attributedText, static_cast<float>(width));
            return juce::roundToInt(std::ceil(layout.getHeight()));
        }
    }

    namespace internal {
        class OfflineActivationWindow : public juce::DialogWindow {
        public:
            OfflineActivationWindow(const juce::String& url, std::function<void(juce::File)> finished)
                : juce::DialogWindow("Offline activation", juce::Colour::fromRGB(30, 36, 43), true),
                  _finished(std::move(finished)) {
                setUsingNativeTitleBar(true);
                setResizable(false, false);
                setContentOwned(new OfflineActivationDialog(url, _finished), false);
                centreWithSize(440, 500);
            }
            void closeButtonPressed() override { _finished(juce::File()); }
        private:
            std::function<void(juce::File)> _finished;
        };

        juce::MessageBoxOptions createAppUpdateDialogOptions(const Unlocker::AppUpdate &appUpdate,
                                                             juce::Component *associatedComponent) {
            return juce::MessageBoxOptions()
                    .withIconType(juce::MessageBoxIconType::QuestionIcon)
                    .withTitle("Update Available")
                    .withMessage("Version " + appUpdate.version + " is available. Update the current app now?")
                    .withButton("Later")
                    .withButton("Skip")
                    .withButton("Go to Update")
                    .withAssociatedComponent(associatedComponent);
        }

        AppUpdateDialogAction getAppUpdateDialogActionForNativeMessageBoxResult(const int result) noexcept {
            switch (result) {
                case 1:
                    return AppUpdateDialogAction::skip;
                case 2:
                    return AppUpdateDialogAction::openUpdate;
                default:
                    return AppUpdateDialogAction::later;
            }
        }
    } // namespace internal

    DefaultUI::DefaultUI(Unlocker &unlockerToUse)
        : _unlocker(unlockerToUse) {
        setOpaque(false);
        setAlwaysOnTop(true);

        _messageLabel.setJustificationType(juce::Justification::centredTop);
        _messageLabel.setColour(juce::Label::textColourId, labelColour);
        _messageLabel.setComponentID("inlay-primary-message");
        _messageLabel.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(),
                                                          14.0f,
                                                          juce::Font::bold)));
        _messageLabel.setMinimumHorizontalScale(1.0f);
        _messageLabel.setInterceptsMouseClicks(false, false);

        _errorLabel.setJustificationType(juce::Justification::centredTop);
        _errorLabel.setColour(juce::Label::textColourId, errorColour);
        _errorLabel.setComponentID("inlay-error-message");
        _errorLabel.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(),
                                                        12.0f,
                                                        juce::Font::plain)));
        _errorLabel.setMinimumHorizontalScale(1.0f);
        _errorLabel.setInterceptsMouseClicks(false, false);

        _messageShadow.setShadowProperties(juce::DropShadow(juce::Colours::black.withAlpha(0.72f), 3, {0, 1}));
        _errorShadow.setShadowProperties(juce::DropShadow(juce::Colours::black.withAlpha(0.72f), 3, {0, 1}));
        _messageLabel.setComponentEffect(&_messageShadow);
        _errorLabel.setComponentEffect(&_errorShadow);

        _primaryButton.setColour(juce::TextButton::buttonColourId, primaryButtonColour);
        _primaryButton.setColour(juce::TextButton::buttonOnColourId, primaryButtonColour.brighter(0.08f));
        _primaryButton.setColour(juce::TextButton::textColourOffId, primaryButtonTextColour);
        _primaryButton.setColour(juce::TextButton::textColourOnId, primaryButtonTextColour);

        _secondaryButton.setColour(juce::TextButton::buttonColourId, secondaryButtonColour);
        _secondaryButton.setColour(juce::TextButton::buttonOnColourId, secondaryButtonColour.brighter(0.12f));
        _secondaryButton.setColour(juce::TextButton::textColourOffId, secondaryButtonTextColour);
        _secondaryButton.setColour(juce::TextButton::textColourOnId, secondaryButtonTextColour);

        addAndMakeVisible(_messageLabel);
        addAndMakeVisible(_errorLabel);
        addAndMakeVisible(_primaryButton);
        addAndMakeVisible(_secondaryButton);
        _offlineSeparator.setText("or", juce::dontSendNotification);
        _offlineSeparator.setComponentID("inlay-offline-separator");
        _offlineSeparator.setJustificationType(juce::Justification::centred);
        _offlineSeparator.setColour(juce::Label::textColourId, labelColour);
        _offlineSeparator.setInterceptsMouseClicks(false, false);
        addChildComponent(_offlineSeparator);
        _offlineLink.setComponentID("inlay-offline-activation");
        _offlineLink.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        _offlineLink.setColour(juce::TextButton::textColourOffId, labelColour);
        _offlineLink.onClick = [this] { showOfflineActivation(); };
        addChildComponent(_offlineLink);

        _unlocker.addChangeListener(this);
        updateContent();
    }

    DefaultUI::~DefaultUI() {
        if (_offlineWindow != nullptr) {
            _offlineWindow->exitModalState(0);
            _offlineWindow.reset();
        }
        stopTimer();
        _activationCooldown.stopTimer();
        _unlocker.removeChangeListener(this);
        _messageLabel.setComponentEffect(nullptr);
        _errorLabel.setComponentEffect(nullptr);
    }

    void DefaultUI::paint(juce::Graphics &g) {
        if (_blurredBackdrop.isValid())
            g.drawImage(_blurredBackdrop, getLocalBounds().toFloat());

        g.fillAll(overlayColour);
    }

    void DefaultUI::resized() {
        auto bounds = getLocalBounds().reduced(16, 8);
        const auto hasTwoButtons = _primaryButton.isVisible() && _secondaryButton.isVisible();
        const auto hasButtons = _primaryButton.isVisible() || _secondaryButton.isVisible();
        const auto shouldStackButtons = hasTwoButtons && getWidth() < minimumHorizontalButtonLayoutWidth;
        const auto hasError = _errorLabel.getText().isNotEmpty();
        const auto preferredMessageHeight = juce::jmax(juce::roundToInt(_messageLabel.getFont().getHeight()),
                                                       getPreferredLabelHeight(_messageLabel, bounds.getWidth()));
        const auto preferredErrorHeight = hasError
                                              ? juce::jmax(juce::roundToInt(_errorLabel.getFont().getHeight()),
                                                           getPreferredLabelHeight(_errorLabel, bounds.getWidth()))
                                              : 0;
        const auto preferredButtonHeight = hasButtons ? getButtonAreaHeight(getWidth(), hasTwoButtons) : 0;
        const auto offlineHeight = _offlineLink.isVisible() ? buttonHeight + 18 + textGap * 2 : 0;
        const auto preferredGaps = (hasError ? textGap : 0) + (hasButtons ? controlsGap : 0);
        const auto preferredGroupHeight = preferredMessageHeight
                                          + preferredErrorHeight
                                          + preferredButtonHeight
                                          + offlineHeight
                                          + preferredGaps;
        auto group = bounds.withSizeKeepingCentre(bounds.getWidth(),
                                                  juce::jmin(bounds.getHeight(), preferredGroupHeight));

        auto availableTextHeight = juce::jmax(0,
                                              group.getHeight()
                                                  - preferredButtonHeight
                                                  - offlineHeight
                                                  - (hasButtons ? controlsGap : 0)
                                                  - (hasError ? textGap : 0));
        const auto errorHeight = hasError ? juce::jmin(preferredErrorHeight, availableTextHeight) : 0;
        const auto messageHeight = juce::jmax(0, availableTextHeight - errorHeight);

        _messageLabel.setBounds(group.removeFromTop(messageHeight));
        if (hasError) {
            group.removeFromTop(textGap);
            _errorLabel.setBounds(group.removeFromTop(errorHeight));
        } else {
            _errorLabel.setBounds({});
        }

        if (hasButtons)
            group.removeFromTop(controlsGap);

        auto buttonArea = group.removeFromTop(preferredButtonHeight);
        const auto compactButtonWidth = juce::jmax(0, juce::jmin(buttonWidth, bounds.getWidth()));
        if (shouldStackButtons) {
            auto buttonsArea = buttonArea.withSizeKeepingCentre(compactButtonWidth, buttonHeight * 2 + buttonGap);
            _primaryButton.setBounds(buttonsArea.removeFromTop(buttonHeight));
            buttonsArea.removeFromTop(buttonGap);
            _secondaryButton.setBounds(buttonsArea.removeFromTop(buttonHeight));
        } else if (hasTwoButtons) {
            auto buttonsArea = buttonArea.withSizeKeepingCentre(compactButtonWidth * 2 + horizontalButtonGap, buttonHeight);
            _primaryButton.setBounds(buttonsArea.removeFromLeft(compactButtonWidth));
            buttonsArea.removeFromLeft(horizontalButtonGap);
            _secondaryButton.setBounds(buttonsArea.removeFromLeft(compactButtonWidth));
        } else if (_primaryButton.isVisible()) {
            _primaryButton.setBounds(buttonArea.withSizeKeepingCentre(compactButtonWidth, buttonHeight));
        } else if (_secondaryButton.isVisible()) {
            _secondaryButton.setBounds(buttonArea.withSizeKeepingCentre(compactButtonWidth, buttonHeight));
        }

        if (_offlineLink.isVisible()) {
            group.removeFromTop(textGap);
            _offlineSeparator.setBounds(group.removeFromTop(18));
            group.removeFromTop(textGap);
            _offlineLink.setBounds(group.removeFromTop(buttonHeight).withSizeKeepingCentre(
                juce::jmin(offlineButtonWidth, bounds.getWidth()), buttonHeight));
        }

        updateBackdrop(false);
    }

    void DefaultUI::refreshBackdrop() {
        updateBackdrop(true);
    }

    void DefaultUI::moved() {
        updateBackdrop(false);
    }

    void DefaultUI::parentHierarchyChanged() {
        if (isVisible() && getParentComponent() != nullptr) {
            toFront(false);
            updateBackdrop(true);
            startTimer(backdropRefreshIntervalMs);
        } else {
            stopTimer();
        }
    }

    void DefaultUI::visibilityChanged() {
        if (isVisible() && getParentComponent() != nullptr) {
            toFront(false);
            updateBackdrop(true);
            startTimer(backdropRefreshIntervalMs);
        } else {
            stopTimer();
        }
    }

    void DefaultUI::timerCallback() {
        refreshBackdrop();
    }

    void DefaultUI::updateBackdrop(const bool forceRefresh) {
        if (_isRefreshingBackdrop || !isVisible() || getWidth() <= 0 || getHeight() <= 0)
            return;

        auto *parent = getParentComponent();
        if (parent == nullptr) {
            _blurredBackdrop = {};
            _backdropParent = nullptr;
            _backdropBounds = {};
            return;
        }

        if (!forceRefresh
            && _blurredBackdrop.isValid()
            && parent == _backdropParent
            && getBounds() == _backdropBounds)
            return;

        const juce::ScopedValueSetter<bool> refreshingBackdrop(_isRefreshingBackdrop, true);
        const auto previousAlpha = getAlpha();
        const auto minimumDimension = static_cast<float>(juce::jmin(getWidth(), getHeight()));
        const auto captureScale = juce::jmax(backdropScale, 1.0f / minimumDimension);

        setAlpha(0.0f);
        auto backdrop = parent->createComponentSnapshot(getBounds(), true, captureScale);
        setAlpha(previousAlpha);

        if (!backdrop.isValid())
            return;

        const auto source = backdrop.createCopy();
        juce::ImageConvolutionKernel blurKernel(backdropBlurKernelSize);
        blurKernel.createGaussianBlur(backdropBlurRadius);
        blurKernel.applyToImage(backdrop, source, backdrop.getBounds());

        _blurredBackdrop = std::move(backdrop);
        _backdropParent = parent;
        _backdropBounds = getBounds();
        repaint();
    }

    void DefaultUI::changeListenerCallback(juce::ChangeBroadcaster *source) {
        if (source != &_unlocker)
            return;

        // startActivation() synchronously sets activationRequired with no error and
        // broadcasts it, so only a departure from that state is the worker's answer.
        // The expected state is fixed rather than read after the call: the worker
        // runs on its own thread and may already have set an error by then.
        if (_isActivationCoolingDown
            && (_unlocker.getStatus() != Unlocker::Status::activationRequired
                || _unlocker.getError().isNotEmpty())) {
            _isActivationCoolingDown = false;
            _activationCooldown.stopTimer();
        }

        updateContent();
    }

    void DefaultUI::startActivation() {
        _unlocker.startActivation();
        beginActivationCooldown();
    }

    void DefaultUI::beginActivationCooldown() {
        _isActivationCoolingDown = true;
        _activationCooldown.startTimer(activationCooldownMs);
        updateContent();
    }

    void DefaultUI::endActivationCooldown() {
        _activationCooldown.stopTimer();
        _isActivationCoolingDown = false;
        updateContent();
    }

    void DefaultUI::updateContent() {
        juce::Logger::writeToLog("DefaultUI::updateContent()");
        using Status = Unlocker::Status;

        const auto error = _unlocker.getError();
        const auto appUpdate = _unlocker.getAppUpdate();
        const auto activationRequired = _unlocker.getStatus() == Status::activationRequired;
        _offlineLink.setVisible(activationRequired && _unlocker.isOfflineActivationEnabled());
        _offlineSeparator.setVisible(_offlineLink.isVisible());
        _offlineLink.setEnabled(!_isActivationCoolingDown);
        if (!activationRequired && _offlineWindow != nullptr) {
            _offlineWindow->exitModalState(0);
            _offlineWindow.reset();
        }

        switch (_unlocker.getStatus()) {
            case Status::undefined:
                break;
            case Status::activationRequired:
                setVisible(true);
                _shownAppUpdateVersion = {};
                _messageLabel.setText(_isActivationCoolingDown ? "Continue activation in browser"
                                                               : "Activation required",
                                      juce::dontSendNotification);
                _errorLabel.setText(error,
                                    juce::dontSendNotification);
                updateButtons("Activate", [this] { startActivation(); });
                break;

            case Status::unlocking:
                setVisible(true);
                _shownAppUpdateVersion = {};
                if (error.isEmpty()) {
                    _messageLabel.setText("Unlocking...", juce::dontSendNotification);
                    _errorLabel.setText({}, juce::dontSendNotification);
                    updateButtons({}, {});
                } else {
                    _messageLabel.setText("Unable to unlock this app.", juce::dontSendNotification);
                    _errorLabel.setText(error, juce::dontSendNotification);
                    updateButtons("Retry",
                                  [this] { _unlocker.retryUnlocking(); },
                                  "Logout",
                                  [this] { _unlocker.logout(); });
                }
                break;

            case Status::unlocked:
                setVisible(false);
                _messageLabel.setText({}, juce::dontSendNotification);
                _errorLabel.setText({}, juce::dontSendNotification);
                updateButtons({}, {});
                if (appUpdate.has_value()) {
                    notifyAppUpdate();
                } else {
                    _shownAppUpdateVersion = {};
                }
                break;
        }

        resized();
        repaint();
    }

    void DefaultUI::showOfflineActivation() {
        if (_offlineWindow != nullptr) return;
        _offlineWindow = std::make_unique<internal::OfflineActivationWindow>(
            _unlocker.generateOfflineActivationLink(), [safeThis = juce::Component::SafePointer<DefaultUI>(this)](juce::File file) {
                if (safeThis == nullptr || safeThis->_offlineWindow == nullptr) return;
                auto window = juce::Component::SafePointer<internal::OfflineActivationWindow>(safeThis->_offlineWindow.get());
                window->setVisible(false);
                window->exitModalState(0);
                juce::MessageManager::callAsync([safeThis, window, file] {
                    if (safeThis == nullptr || window == nullptr || safeThis->_offlineWindow.get() != window.getComponent()) return;
                    safeThis->_offlineWindow.reset();
                    if (file != juce::File() && safeThis->_unlocker.getStatus() == Unlocker::Status::activationRequired)
                        safeThis->_unlocker.loadOfflineActivationFile(file);
                });
            });
        _offlineWindow->setVisible(true);
        _offlineWindow->enterModalState(true, nullptr, false);
    }

    void DefaultUI::updateButtons(const juce::String &primaryText,
                                     std::function<void()> primaryAction,
                                     const juce::String &secondaryText,
                                     std::function<void()> secondaryAction) {
        _primaryButton.setButtonText(primaryText);
        _primaryButton.onClick = std::move(primaryAction);
        _primaryButton.setVisible(primaryText.isNotEmpty());
        _primaryButton.setEnabled(!_isActivationCoolingDown);

        _secondaryButton.setButtonText(secondaryText);
        _secondaryButton.onClick = std::move(secondaryAction);
        _secondaryButton.setVisible(secondaryText.isNotEmpty());
    }

    void DefaultUI::notifyAppUpdate() {
        juce::Logger::writeToLog("DefaultUI::notifyAppUpdate");
        const auto appUpdate = _unlocker.getAppUpdate();
        if (!appUpdate.has_value() || appUpdate->version == _shownAppUpdateVersion)
            return;

        _shownAppUpdateVersion = appUpdate->version;

        auto options = internal::createAppUpdateDialogOptions(*appUpdate, this);

        juce::NativeMessageBox::showAsync(options,
                                          juce::ModalCallbackFunction::create(
                                              [safeThis = juce::Component::SafePointer<DefaultUI>(this)](int result) {
                                                  if (safeThis == nullptr)
                                                      return;

                                                  switch (internal::getAppUpdateDialogActionForNativeMessageBoxResult(result)) {
                                                      case internal::AppUpdateDialogAction::openUpdate:
                                                          if (const auto update = safeThis->_unlocker.getAppUpdate())
                                                              safeThis->_unlocker.openWebsite(update->url);
                                                          break;
                                                      case internal::AppUpdateDialogAction::skip:
                                                          safeThis->_unlocker.skipCurrentAppUpdateVersion();
                                                          break;
                                                      case internal::AppUpdateDialogAction::later:
                                                          break;
                                                  }
                                              }));
    }
} // namespace inlay
