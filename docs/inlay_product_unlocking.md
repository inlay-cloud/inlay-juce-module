# inlay_product_unlocking

`inlay_product_unlocking` is a JUCE module that adds Inlay product activation and local license validation to audio plugins.

Starting from scratch? The [JUCE quickstart](https://inlay.cloud/docs/juce-quickstart/) gives the shortest path to a working activation, with a prompt for AI coding agents.

The module is intentionally small from the plugin's point of view:

- `inlay::Unlocker` owns license state, activation, persistence, refresh, logout, and update checks.
- `inlay::DefaultUI` is an optional ready-to-use activation overlay for locked products.
- Plugin code can use `unlocker.isLocked()` as a simple realtime-safe guard for protected behaviour.

The main public files are:

- `inlay_product_unlocking.h`
- `Unlocker.h`
- `DefaultUI.h`

Internal API, token validation, network access, callback listener implementation, and module tests live under `internal/`.

## Core Concept

Inlay protects a product by requiring a valid local access token before protected functionality is available. Activation starts in the plugin, continues in the user's browser, and returns to the plugin through a local callback listener. After activation, the module stores the identity token and signed access token under the user's application data directory for the configured Inlay product ID.

On every startup, the module reads the saved access token and verifies it locally before unlocking. Verification checks the token's RSA-SHA256 signature with the configured public key and confirms that its product ID, device ID, issue time, expiration time, and user identity are valid. A valid unexpired token can therefore unlock the product without a network connection.

The module contacts the Inlay server only when it needs to obtain or renew access: during browser activation, when startup finds no valid saved access token but a saved identity token is available, and when a valid token has reached its configured refresh interval. Refreshing happens in the background after the product has already been unlocked; a temporary network failure does not lock an otherwise valid token. If a token expires before it can be renewed, the product remains locked until the module can obtain and locally validate a new token.

Token expiration and refresh interval are set in the access token returned by the server, so they can be adjusted per product without updating the plugin. Shorter expiration times and more frequent refreshes reduce the time that access can continue after a server-side change, but require the plugin to be online more often. Longer expiration times and less frequent refreshes provide a more offline-friendly experience, with the corresponding security tradeoff.

At runtime, the unlocker has four states:

| Status | Meaning |
| --- | --- |
| `inlay::Unlocker::Status::undefined` | Initial state before `startup()` has been called. |
| `inlay::Unlocker::Status::activationRequired` | No usable persisted activation is available. The user must activate in the browser. |
| `inlay::Unlocker::Status::unlocking` | Activation, unlock, retry, or refresh work is in progress, or unlocking failed and can be retried. |
| `inlay::Unlocker::Status::unlocked` | Local access is valid and protected functionality can be enabled. |

`Unlocker` inherits from `juce::ChangeBroadcaster`. UI and other message-thread code can register a `juce::ChangeListener` and read `getStatus()`, `getError()`, `getCurrentUser()`, and `getAppUpdate()` when state changes.

For realtime code, use `isLocked()`. It is the only public state method intended for audio-thread use.

## Requirements

- A JUCE 8 plugin or application project.
- C++17 or newer.
- CMake 3.22 or newer, or Projucer.
- For Linux builds, JUCE needs libcurl for HTTPS: set `JUCE_USE_CURL=1` and, with CMake, `NEEDS_CURL TRUE` in `juce_add_plugin` or `juce_add_gui_app`. The JUCE CMake plugin template turns it off.

## Module Installation

Use the latest release tag of the module, not the `main` branch. The [tags page](https://github.com/inlay-cloud/inlay-juce-module/tags) lists the releases. The examples below use `v1.1.1`, the current release.

The module declares these JUCE dependencies:

- `juce_core`
- `juce_cryptography`
- `juce_events`
- `juce_gui_basics`
- `juce_product_unlocking`

### Installing with CMake

Make sure JUCE is available before adding this repository. Inlay reuses the
existing `juce::juce_core` target and does not fetch or vendor JUCE when it is
added to another project.

#### CMake option 1: FetchContent

Add the repository after JUCE is made available and before your `juce_add_plugin` or `juce_add_gui_app` call:

```cmake
include(FetchContent)

FetchContent_Declare(
    inlay_juce_module
    GIT_REPOSITORY https://github.com/inlay-cloud/inlay-juce-module.git
    GIT_TAG        v1.1.1
)

FetchContent_MakeAvailable(inlay_juce_module)
```

#### CMake option 2: git submodule

Add this repository as a submodule somewhere in your project and check out the release tag, for example:

```sh
git submodule add https://github.com/inlay-cloud/inlay-juce-module.git third_party/inlay-juce-module
git -C third_party/inlay-juce-module checkout v1.1.1
git add third_party/inlay-juce-module
```

Then add it from your root `CMakeLists.txt` before your plugin or app target:

```cmake
add_subdirectory(third_party/inlay-juce-module EXCLUDE_FROM_ALL)
```

To update the submodule later, check out the newer release tag:

```sh
git -C third_party/inlay-juce-module fetch --tags
git -C third_party/inlay-juce-module checkout <new-tag>
git add third_party/inlay-juce-module
```

After your `juce_add_plugin` or `juce_add_gui_app` call, link the module target
to your plugin or app target:

```cmake
target_link_libraries(MyPluginTarget
    PRIVATE
        inlay::inlay_product_unlocking)
```

### Installing with Projucer

Put the release tag of this repository inside your project folder. In a Git repository, add it as a submodule with the commands above. Otherwise, clone the tag:

```sh
git clone --depth 1 --branch v1.1.1 https://github.com/inlay-cloud/inlay-juce-module.git third_party/inlay-juce-module
```

In Projucer, use "Add a module from a specified folder" and select:

```text
third_party/inlay-juce-module/modules/inlay_product_unlocking
```

If you keep the repository somewhere else, select the equivalent
`modules/inlay_product_unlocking` folder from that checkout.

Then check the project:

- All the [JUCE dependencies](#module-installation) listed above are in the project. `juce_cryptography` and `juce_product_unlocking` are often missing.
- Every exporter has a module path for each added module, unless that module uses global paths. Paths are relative to the folder of the `.jucer` file.
- The Inlay module does not use global paths.

If you edit the `.jucer` file directly instead, each module needs an entry in `<MODULES>` and a `<MODULEPATH>` in every exporter. The `path` is the folder that contains the module folder, not the module folder itself:

```xml
<!-- In <MODULES> -->
<MODULE id="inlay_product_unlocking" useGlobalPath="0"/>

<!-- In <MODULEPATHS> of every exporter -->
<MODULEPATH id="inlay_product_unlocking" path="third_party/inlay-juce-module/modules"/>
```

Save the project, in Projucer or from the command line, and rebuild:

```sh
Projucer --resave MyPlugin.jucer
```

Saving regenerates `Builds/` and `JuceLibraryCode/`, so do not edit them by hand.

## Basic Integration

Include the module from plugin code:

```cpp
#include <inlay_product_unlocking/inlay_product_unlocking.h>
```

Create one unlocker for the protected product. In a plugin, keep it in the processor, not in the editor, because the processor lives independently of editor windows:

```cpp
class MyProcessor : public juce::AudioProcessor
{
public:
    MyProcessor();

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    bool isLocked() const { return _unlocker.isLocked(); }
    bool isUnlocked() const { return ! _unlocker.isLocked(); }

    inlay::Unlocker& getUnlocker() { return _unlocker; }
    const inlay::Unlocker& getUnlocker() const { return _unlocker; }

private:
    inlay::Unlocker _unlocker;
};
```

Configure the unlocker with the product ID and public key from the product's **Project setup guide** in Inlay Console. Inlay has two environments, each with its own Console, product IDs and public keys, so take all the values from the same one:

| Environment | Use | Console | `apiURL` |
| --- | --- | --- | --- |
| production | Released plugins and real customers. | [console.inlay.cloud](https://console.inlay.cloud) | Leave empty. |
| sandbox | Trying things out, no subscription required. | [console-dev.inlay.cloud](https://console-dev.inlay.cloud) | `https://api-dev.inlay.cloud` |

```cpp
namespace
{
    inlay::Unlocker::Config makeUnlockerConfig()
    {
        inlay::Unlocker::Config config;
        config.productId = "YOUR_INLAY_PRODUCT_ID";
        config.publicKey = "YOUR_COMPANY_PUBLIC_KEY";

        // Sandbox only. Leave unset for production.
        // config.apiURL = "https://api-dev.inlay.cloud";

        return config;
    }
}

MyProcessor::MyProcessor()
    : _unlocker (makeUnlockerConfig())
{
    _unlocker.startup();
}
```

The default UI blocks editor interaction, but it does not protect audio or MIDI processing by itself. Guard protected processing with the realtime-safe lock flag:

```cpp
void MyProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                juce::MidiBuffer& midi)
{
    if (_unlocker.isLocked())
    {
        // Clear only the outputs: input-only channels, such as a sidechain,
        // may be read-only host memory.
        for (int channel = 0; channel < getTotalNumOutputChannels(); ++channel)
            buffer.clear (channel, 0, buffer.getNumSamples());

        midi.clear();
        return;
    }

    // Protected processing goes here.
}
```

Put this guard at the start of every `processBlock` overload that the processor implements, including the double-precision one, before any processing.

Do not call `getStatus()`, `getError()`, `getCurrentUser()`, or other non-realtime methods from the audio thread.

## Default UI

Offline activation can be enabled by setting `config.offlineActivationEnabled = true` before constructing the unlocker. When activation is required, the default UI displays **Activate offline**. Scan the QR code with an internet-connected device, complete activation there, transfer the downloaded `.inlay-activation` file to the product computer, and open it in the dialog.

Offline activation requires Inlay Plus. Without it, a buyer who opens the offline activation link sees "Offline activation is not available for this product" with your company's support email. The module does not check your plan and shows **Activate offline** whenever the option is enabled, so enable it only if your company is on Inlay Plus.

Custom UIs can check `isOfflineActivationEnabled()`, obtain the URL with `generateOfflineActivationLink()`, and pass the selected `juce::File` to `loadOfflineActivationFile()`. Import runs asynchronously and reports its result through the usual status and change notifications. If an expired license shows the Retry and Logout screen while offline, select **Logout** to return to activation.

`inlay::DefaultUI` is a `juce::Component` that listens to an `Unlocker` and shows:

- an Activate button when browser activation is required,
- Unlocking status while work is in progress,
- Retry and Logout buttons when unlocking reports an error,
- an update prompt when Inlay reports a newer app version.

Add it to an editor and keep the referenced unlocker alive for the full lifetime of the component:

- Add it with `addChildComponent`, not `addAndMakeVisible`: it shows and hides itself.
- Add it before the editor calls `setSize`, so that `resized()` lays it out.
- In `resized()`, give it the whole editor and bring it to the front, so that it stays on top of everything else.

```cpp
class MyEditor : public juce::AudioProcessorEditor
{
public:
    explicit MyEditor (MyProcessor& processorToEdit)
        : juce::AudioProcessorEditor (processorToEdit),
          _processor (processorToEdit),
          _inlockerUI (processorToEdit.getUnlocker())
    {
        addAndMakeVisible (_mainContent);
        addChildComponent (_inlockerUI);

        setSize (600, 400);
    }

    void resized() override
    {
        const auto bounds = getLocalBounds();

        _mainContent.setBounds (bounds);
        _inlockerUI.setBounds (bounds);
        _inlockerUI.toFront (false);
    }

private:
    MyProcessor& _processor;
    juce::Component _mainContent;
    inlay::DefaultUI _inlockerUI;
};
```

The default UI hides itself when the unlocker reaches `Status::unlocked`.

If the plugin has no editor class of its own (no editor, or it returns a `juce::GenericAudioProcessorEditor`), create a minimal `juce::AudioProcessorEditor` to host the default UI, and return it from `createEditor()`, with `hasEditor()` returning `true`. To keep the generic controls, add a `juce::GenericAudioProcessorEditor` to it as a child component, as the [Arpeggiator example](../examples/ArpeggiatorTutorial/Source/ArpeggiatorEditor.cpp) does.

Keep project-specific layout and styling outside this module. Treat `DefaultUI` as the stock implementation, wrap it from the host plugin when needed, and build a custom UI instead of editing module files for product-specific behaviour.

## Custom UI

Build custom UI by listening to the unlocker:

```cpp
class ActivationPanel : public juce::Component,
                        private juce::ChangeListener
{
public:
    explicit ActivationPanel (inlay::Unlocker& unlockerToUse)
        : _unlocker (unlockerToUse)
    {
        _unlocker.addChangeListener (this);
        updateContent();
    }

    ~ActivationPanel() override
    {
        _unlocker.removeChangeListener (this);
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster* source) override
    {
        if (source == &_unlocker)
            updateContent();
    }

    void updateContent()
    {
        switch (_unlocker.getStatus())
        {
            case inlay::Unlocker::Status::activationRequired:
                // Show Activate. Call _unlocker.startActivation().
                break;

            case inlay::Unlocker::Status::unlocking:
                // Show progress, or Retry/Logout when getError() is not empty.
                break;

            case inlay::Unlocker::Status::unlocked:
                // Hide lock UI and enable protected controls.
                break;

            case inlay::Unlocker::Status::undefined:
                break;
        }
    }

    inlay::Unlocker& _unlocker;
};
```

Useful methods for custom UI:

| Method | Use |
| --- | --- |
| `startup()` | Starts loading and validating local license state. Call once after constructing the unlocker. |
| `startActivation()` | Starts browser-based activation. Usually called from an Activate button. |
| `retryUnlocking()` | Retries after an unlocking error. |
| `logout()` | Clears local activation state and returns to activation required. |
| `getStatus()` | Returns the current status for UI/message-thread code. |
| `getError()` | Returns the last user-facing error message. |
| `getCurrentUser()` | Returns the activated user's email address when available. |
| `getAccessInfo()` | Returns an optional snapshot of the current license and token while unlocked. |
| `getAppUpdate()` | Returns available app update information when visible. |
| `skipCurrentAppUpdateVersion()` | Hides the currently visible app update version. |
| `openWebsite(url)` | Opens a URL in the user's default browser. |
| `isLocked()` | Realtime-safe lock check for protected code paths. |

A change listener can call `getAccessInfo()` whenever it receives a notification, including while the status stays `unlocked`. Use `licenseType`, `licenseID`, and `licenseExpiresAt` to display a trial, term, or perpetual license.

`expiresAt` gives the expiration of the current token, and `grantedAt` gives its issue time. `lastRefreshFailed` indicates whether a background refresh failed while the current token remained in use. `refreshUntil` gives the scheduled refresh deadline, or `juce::Time()` when scheduled refresh is disabled.

The expected custom UI flow is:

1. `startup()` moves the unlocker out of `Status::undefined`.
2. In `Status::activationRequired`, show Activate and call `startActivation()` from the user's action.
3. In `Status::unlocking`, show progress. If `getError()` is not empty, offer Retry and Logout actions.
4. In `Status::unlocked`, hide blocking UI and enable the protected experience.

## Configuration

`inlay::Unlocker::Config` accepts:

| Field | Required | Meaning |
| --- | --- | --- |
| `productId` | Yes | Inlay product ID for the plugin or application. |
| `publicKey` | Yes | Public key used to verify access tokens for this product and device. |
| `apiURL` | No | API base URL override. Leave empty to use `https://api.inlay.cloud`. |

Use a separate Inlay product ID for each separately licensed product. Do not reuse a host plugin product ID for add-ons or other separately sold content.

## Console Setup and Test License

You do these steps yourself: an AI coding agent must not sign in, start a subscription, create licenses or activate the plugin, though it can put the product ID and public key you give it into the configuration.

1. Sign in to the Inlay Console of your [environment](#basic-integration), create a company and add a product.
2. Open **Project setup guide** for the product and put its product ID and public key into the unlocker configuration.
3. Start a free trial or a subscription if the Console asks for it.
4. Open **Licenses** and create a license for your own email and the product.
5. Build and open the plugin. It shows the activation screen.
6. Click **Activate** and sign in with the same email. The plugin unlocks.

## Local Persistence

The module stores activation data below the user's application data directory:

```text
InlayCloud/<productId>/
```

The stored data currently includes:

| File | Purpose |
| --- | --- |
| `id-token` | Persisted identity token used to request fresh access. |
| `access-token` | Persisted access token validated locally before unlocking. |
| `lock.json` | Lightweight cross-instance lock used while refreshing access. |
| `activation-event.json` | Cross-instance activation event used to wake other plugin instances after activation. |
| `update.json` | Cached app update information returned by Inlay. |
| `skipped-update.json` | App update version skipped by the user. |

Calling `logout()` clears the saved identity/access state and moves the unlocker back to `Status::activationRequired`.

## App Updates

Inlay access responses can include application update information. The unlocker caches that information locally and exposes it through `getAppUpdate()` when:

- a version and URL are available,
- the version is not the currently running plugin/app version,
- the user has not skipped that version.

`DefaultUI` shows a native update prompt after unlock. Custom UI can call `getAppUpdate()`, `skipCurrentAppUpdateVersion()`, and `openWebsite()` directly.

## Integration Checklist

1. Add the module to the JUCE project.
2. Include `<inlay_product_unlocking/inlay_product_unlocking.h>`.
3. Create one `inlay::Unlocker` per protected product instance.
4. Provide `productId` and `publicKey` from the Inlay Console.
5. Call `startup()` once after constructing the unlocker.
6. Use `isLocked()` to guard protected realtime/audio behaviour.
7. Add `inlay::DefaultUI` to the editor, or build a custom `ChangeListener` UI.
8. Keep activation and UI methods on the message thread.
9. Add Logout and app-update handling when the plugin needs custom controls.

## Development Notes

- Keep one unlocker per protected product instance.
- Construct `DefaultUI` only after the referenced unlocker exists.
- Call `startup()` once after constructing the unlocker.
- Call `startActivation()`, `retryUnlocking()`, `logout()`, and update-related methods from UI/message-thread code.
- Use `isLocked()` from realtime/audio code.
- Use `ChangeBroadcaster` updates for editor state instead of polling.
- Functions that can fail should return `juce::Result` when adding new public API.
