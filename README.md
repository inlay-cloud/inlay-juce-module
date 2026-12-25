[![Tests](https://github.com/inlay-cloud/inlay-juce-module/actions/workflows/ci.yml/badge.svg)](https://github.com/inlay-cloud/inlay-juce-module/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://github.com/inlay-cloud/inlay-juce-module/blob/main/LICENSE)

# Inlay JUCE Module

Inlay is a licensing and activation service for commercial audio plugins built with JUCE or HISE.

Customers activate by signing in through the browser, activated plugins work offline, and licenses are issued automatically from your store, for a flat subscription fee with no commission on sales.

This repository is the JUCE module, `inlay_product_unlocking`, for plugin developers who sell their plugins.

![The ready-made activation screen over the Field 01 demo synthesiser: the blurred plugin editor behind the text "Activation required" and an "Activate" button](https://raw.githubusercontent.com/inlay-cloud/inlay-juce-module/main/docs/images/activation-screen.png)

- [Website and pricing](https://inlay.cloud)
- [Documentation](https://inlay.cloud/docs/)
- [Example plugins](https://github.com/inlay-cloud/inlay-juce-module#examples)
- [Demo video](https://www.youtube.com/watch?v=F2JU75bMwr8)
- [Inlay Console](https://console.inlay.cloud) (production) and [Inlay Console dev](https://console-dev.inlay.cloud) (sandbox for trying things out, no subscription required)

## What you get

- Activation by signing in through the browser.
- Offline use after activation, while the locally validated access token has not expired.
- A ready-made activation UI (`inlay::DefaultUI`), or your own UI on top of `inlay::Unlocker`.
- Device limits per license.
- Update notifications for your users.
- Offline activation for computers without internet access (requires Inlay Plus).

## How it works

1. A customer buys your plugin. Inlay issues the license automatically from your store (Stripe, Paddle, FastSpring, Payhip, Gumroad, Shopify or WooCommerce), or you create a license or license keys in the Console.
2. The customer clicks **Activate** in the plugin and signs in through the browser.
3. The browser returns to the plugin, which stores a signed access token and unlocks.
4. The plugin validates the token locally on startup, so it works offline until the token expires. When online, it refreshes access in the background.

## Quick start

The [JUCE quickstart](https://inlay.cloud/docs/juce-quickstart/) on the website covers the same path. Add the module with your AI coding agent, or follow the numbered steps by hand.

### Requirements

- A JUCE 8 plugin project (this repository is tested with JUCE 8.0.12).
- C++17 or newer.
- CMake 3.22 or newer, or Projucer.
- For Linux builds, JUCE needs libcurl for HTTPS: set `JUCE_USE_CURL=1` and, with CMake, `NEEDS_CURL TRUE` in `juce_add_plugin` or `juce_add_gui_app`. The JUCE CMake plugin template turns it off.

### Add it with your AI coding agent

Copy this prompt and give it to your coding agent in your plugin's project folder. It works with CMake and Projucer projects. The agent asks which environment to set up, sandbox or production, and for the product ID and public key, so set up the product as in [step 1](https://github.com/inlay-cloud/inlay-juce-module#1-set-up-the-product-in-the-console) first. If you do not have the values yet, it leaves placeholders.

<!-- The source of this prompt is https://inlay.cloud/docs/juce-quickstart/. Change it there first, then copy it here unchanged. -->

```text
Add Inlay license activation, with its default activation screen, to the JUCE audio plugin in this folder.

Follow the integration guide at this link, not the copy of it inside a release:
https://github.com/inlay-cloud/inlay-juce-module/blob/main/docs/inlay_product_unlocking.md

- Use the latest release tag of the Inlay module.
- Make the smallest change that does the job.
- If this is not a JUCE plugin, or it already has licensing code, or it does not meet the guide's requirements, stop and tell me.
- Before you change anything, ask me which Inlay environment to set up, sandbox or production, and for the product ID and public key from the Project setup guide in that environment's Inlay Console. Wait for my answers. If I do not have the values yet, leave clearly marked placeholders. Do not ask me for passwords, tokens or API keys.
- Build the plugin with all build output in a new folder outside the project. If you cannot build it, say so and do not claim that the integration works.
- At the end, tell me which files you changed, the build command and its result, and what is left for me to do.
```

### 1. Set up the product in the Console

Sign in to [Inlay Console](https://console.inlay.cloud), create a company and add a product. Open **Project setup guide** for the product and copy its product ID and public key. Start a free trial or a subscription if the Console asks for it.

The dev Console is a separate sandbox environment that does not require a subscription. Its product IDs and public keys work only with the dev API, so set `apiURL` to `https://api-dev.inlay.cloud` in step 3. With the production Console, leave `apiURL` unset.

### 2. Add the module

With CMake, make JUCE available first, then add this to your `CMakeLists.txt`:

```cmake
include(FetchContent)

FetchContent_Declare(
    inlay_juce_module
    GIT_REPOSITORY https://github.com/inlay-cloud/inlay-juce-module.git
    GIT_TAG        v1.1.1
)

FetchContent_MakeAvailable(inlay_juce_module)

# After juce_add_plugin:
target_link_libraries(MyPlugin
    PRIVATE
        inlay::inlay_product_unlocking)
```

With Projucer, download the [v1.1.1 release](https://github.com/inlay-cloud/inlay-juce-module/tree/v1.1.1) of this repository and add the `modules/inlay_product_unlocking` folder as a module. See [installation](https://github.com/inlay-cloud/inlay-juce-module/blob/main/docs/inlay_product_unlocking.md#module-installation) for details and the git submodule option.

### 3. Create the unlocker

Keep one `inlay::Unlocker` in your processor, so it lives independently of editor windows:

```cpp
#include <inlay_product_unlocking/inlay_product_unlocking.h>

inline inlay::Unlocker::Config makeUnlockerConfig()
{
    inlay::Unlocker::Config config;
    config.productId = "YOUR_INLAY_PRODUCT_ID";
    config.publicKey = "YOUR_COMPANY_PUBLIC_KEY";
    // config.apiURL = "https://api-dev.inlay.cloud"; // dev Console only
    return config;
}

// In your AudioProcessor class:
public:
    inlay::Unlocker& getUnlocker() { return unlocker; }

private:
    inlay::Unlocker unlocker { makeUnlockerConfig() };
```

Call `startup()` once, in the processor constructor:

```cpp
unlocker.startup();
```

### 4. Show the activation screen

Add `inlay::DefaultUI` to your editor. It shows itself while the plugin is locked and hides once it is unlocked, so add it with `addChildComponent`:

```cpp
// In your AudioProcessorEditor class (MyProcessor is your processor class):
    inlay::DefaultUI unlockerUI;

// In the editor constructor:
MyEditor::MyEditor (MyProcessor& p)
    : AudioProcessorEditor (p),
      unlockerUI (p.getUnlocker())
{
    addChildComponent (unlockerUI);
    setSize (600, 400);
}

// In resized():
void MyEditor::resized()
{
    unlockerUI.setBounds (getLocalBounds());
    unlockerUI.toFront (false);
}
```

If your plugin has no editor class of its own, or uses `juce::GenericAudioProcessorEditor`, see [Default UI](https://github.com/inlay-cloud/inlay-juce-module/blob/main/docs/inlay_product_unlocking.md#default-ui) in the full guide.

### 5. Protect the audio

The activation screen blocks the editor, but it does not protect audio or MIDI processing. Guard it with the realtime-safe `isLocked()`:

```cpp
void MyProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                juce::MidiBuffer& midi)
{
    if (unlocker.isLocked())
    {
        // Clear only the outputs: input-only channels, such as a sidechain,
        // may be read-only host memory.
        for (int channel = 0; channel < getTotalNumOutputChannels(); ++channel)
            buffer.clear (channel, 0, buffer.getNumSamples());

        midi.clear();
        return;
    }

    // Your processing.
}
```

Put this guard at the start of every `processBlock` overload your processor implements, including the double-precision one.

### 6. Check it with a test license

1. In the Console, open **Licenses** and create a license for your own email and the product.
2. Build and open the plugin. It shows the activation screen and produces no sound.
3. Click **Activate** and sign in with the same email. The plugin unlocks.

To return to the locked state, call `unlocker.logout()`.

## Examples

Both are plugins you can build from this repository, as Standalone or VST3. Replace their product ID, public key and API URL with yours. In both, Cmd/Ctrl+L logs out.

| Example | What it shows |
| --- | --- |
| [Field 01 Demo](https://github.com/inlay-cloud/inlay-juce-module/blob/main/examples/Field01Demo/README.md) | A synthesiser with its own UI: the activation screen over a custom editor, locked audio, offline activation (requires Inlay Plus). CMake. |
| [Arpeggiator](https://github.com/inlay-cloud/inlay-juce-module/tree/main/examples/ArpeggiatorTutorial) | A MIDI effect based on the JUCE arpeggiator tutorial: the activation screen over a generic editor. CMake or Projucer. |

`cmake -S . -B build && cmake --build build --target Field01Demo_Standalone` builds the first one; use `ArpeggiatorTutorial_Standalone` for the second.

## Documentation

- [Full integration guide](https://github.com/inlay-cloud/inlay-juce-module/blob/main/docs/inlay_product_unlocking.md), also [on the website](https://inlay.cloud/docs/integrating-inlay-product-unlocking-juce/): custom UI, offline activation, app updates, local persistence.
- [Data sent to the Inlay backend](https://github.com/inlay-cloud/inlay-juce-module/blob/main/docs/privacy-data.md) and the [privacy notice](https://inlay.cloud/privacy).

## Support, security and license

- Bugs and integration questions: [GitHub issues](https://github.com/inlay-cloud/inlay-juce-module/issues) or info@inlay.cloud.
- Security issues and activation bypasses: report privately, see [SECURITY.md](https://github.com/inlay-cloud/inlay-juce-module/blob/main/SECURITY.md).
- Building and testing this repository: [CONTRIBUTING.md](https://github.com/inlay-cloud/inlay-juce-module/blob/main/CONTRIBUTING.md).
- The module is licensed under the [MIT License](https://github.com/inlay-cloud/inlay-juce-module/blob/main/LICENSE). Using it requires an Inlay account; see [pricing](https://inlay.cloud).
