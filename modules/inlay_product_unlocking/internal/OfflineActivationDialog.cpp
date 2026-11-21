#include "OfflineActivationDialog.h"
#include "third_party/qrcodegen/qrcodegen.hpp"

namespace inlay::internal {
    juce::Image makeOfflineActivationQrImage(const juce::String& url) {
        try {
            const auto qr = qrcodegen::QrCode::encodeText(url.toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM);
            constexpr int quietZone = 4;
            const auto size = qr.getSize() + quietZone * 2;
            juce::Image image(juce::Image::RGB, size, size, true);
            juce::Graphics graphics(image);
            graphics.fillAll(juce::Colours::white);
            graphics.setColour(juce::Colours::black);
            for (int y = 0; y < qr.getSize(); ++y)
                for (int x = 0; x < qr.getSize(); ++x)
                    if (qr.getModule(x, y)) graphics.fillRect(x + quietZone, y + quietZone, 1, 1);
            return image;
        } catch (const qrcodegen::data_too_long&) {
            return {};
        }
    }

    OfflineActivationDialog::OfflineActivationDialog(const juce::String& url,
                                                     std::function<void(juce::File)> onFinished)
        : _qr(makeOfflineActivationQrImage(url)), _onFinished(std::move(onFinished)) {
        _scanHint.setText(_qr.isValid() ? "Scan the QR code with a device connected to the internet"
                                       : "Could not create the activation QR code. Close this dialog and try again.",
                          juce::dontSendNotification);
        _fileHint.setText("Finish activation on that device, then transfer the activation file to this computer and open it here.",
                          juce::dontSendNotification);
        for (auto* label : {&_scanHint, &_fileHint}) {
            label->setJustificationType(juce::Justification::centred);
            label->setColour(juce::Label::textColourId, juce::Colours::white);
            addAndMakeVisible(*label);
        }
        _open.setComponentID("inlay-offline-open");
        _cancel.setComponentID("inlay-offline-cancel");
        _open.onClick = [this] { openFile(); };
        _cancel.onClick = [this] { _onFinished(juce::File()); };
        addChildComponent(_open);
        _open.setVisible(_qr.isValid());
        addAndMakeVisible(_cancel);
    }

    void OfflineActivationDialog::paint(juce::Graphics& graphics) {
        graphics.fillAll(juce::Colour::fromRGB(30, 36, 43));
        if (!_qr.isValid()) return;
        auto area = getLocalBounds().reduced(20).withTrimmedTop(55).withTrimmedBottom(115);
        const auto scale = juce::jmin(area.getWidth(), area.getHeight()) / _qr.getWidth();
        if (scale <= 0) return;
        const auto size = scale * _qr.getWidth();
        graphics.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        graphics.drawImage(_qr, area.withSizeKeepingCentre(size, size).toFloat());
    }

    void OfflineActivationDialog::resized() {
        auto area = getLocalBounds().reduced(20);
        _scanHint.setBounds(area.removeFromTop(48));
        auto bottom = area.removeFromBottom(108);
        _fileHint.setBounds(bottom.removeFromTop(65));
        auto buttons = bottom.removeFromBottom(28).withSizeKeepingCentre(200, 28);
        _cancel.setBounds(buttons.removeFromRight(96));
        _open.setBounds(buttons.removeFromLeft(96));
    }

    void OfflineActivationDialog::openFile() {
        if (_chooser != nullptr) return;
        _chooser = std::make_unique<juce::FileChooser>("Open activation file", juce::File(), "*.inlay-activation");
        _chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safeThis = juce::Component::SafePointer<OfflineActivationDialog>(this)](const juce::FileChooser& chooser) {
                if (safeThis == nullptr) return;
                const auto file = chooser.getResult();
                juce::MessageManager::callAsync([safeThis, file] {
                    if (safeThis == nullptr) return;
                    safeThis->_chooser.reset();
                    if (file != juce::File()) safeThis->_onFinished(file);
                });
            });
    }
}
