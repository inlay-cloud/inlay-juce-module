#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace inlay::internal {
    juce::Image makeOfflineActivationQrImage(const juce::String& url);

    class OfflineActivationDialog : public juce::Component {
    public:
        OfflineActivationDialog(const juce::String& url, std::function<void(juce::File)> onFinished);
        void paint(juce::Graphics& graphics) override;
        void resized() override;

    private:
        void openFile();
        juce::Image _qr;
        juce::Label _scanHint;
        juce::Label _fileHint;
        juce::TextButton _open{"Open"};
        juce::TextButton _cancel{"Cancel"};
        std::unique_ptr<juce::FileChooser> _chooser;
        std::function<void(juce::File)> _onFinished;
    };
}
