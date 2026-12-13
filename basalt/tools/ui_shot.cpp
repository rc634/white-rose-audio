// Linux test builds only: draws the panel to a PNG while a bass note plays (ui_shot out.png).
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    BasaltProcessor p;
    p.setPlayConfigDetails(1, 1, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    if (argc > 2) { auto* q = p.params.getParameter("geq3"); q->setValueNotifyingHost(0.8f); p.params.getParameter("geq8")->setValueNotifyingHost(0.25f); }
    juce::MidiBuffer midi;
    double ph = 0;
    for (int b = 0; b < 60; ++b) {
        juce::AudioBuffer<float> block(1, 512);
        for (int i = 0; i < 512; ++i) {
            ph += 2 * 3.14159265358979 * 55.0 / 48000.0;
            double s = 0;
            for (int h = 1; h <= 12; ++h) s += std::sin(ph * h + 0.3 * h) / h * std::exp(-0.25 * h);
            block.setSample(0, i, float(0.25 * s));
        }
        p.processBlock(block, midi);
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    ed->setSize(BasaltEditor::kWidth * 3, BasaltEditor::kHeight * 3);
    const juce::Image img = ed->createComponentSnapshot(ed->getLocalBounds(), false, 1.f);
    juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "panel.png");
    out.deleteFile();
    juce::FileOutputStream os(out);
    juce::PNGImageFormat png;
    png.writeImageToStream(img, os);
    return 0;
}
