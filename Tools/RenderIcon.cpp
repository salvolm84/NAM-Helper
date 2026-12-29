// Renders Resources/AppIcon.png from the shared icon drawing (Source/UI/AppIcon.h).
//   cmake -S . -B build -DNAM_BUILD_TOOLS=ON && cmake --build build --target NAMHelperIconRenderer
//   ./build/NAMHelperIconRenderer_artefacts/Release/NAMHelperIconRenderer Resources/AppIcon.png [size]

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>

#include <iostream>

#include "UI/AppIcon.h"

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: NAMHelperIconRenderer <out.png> [size]\n";
        return 1;
    }

    juce::ScopedJuceInitialiser_GUI init;
    const int size = argc > 2 ? juce::jlimit (16, 4096, juce::String (argv[2]).getIntValue()) : 1024;
    const auto image = appicon::render (size);

    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    out.getParentDirectory().createDirectory();
    out.deleteFile();
    juce::FileOutputStream stream (out);

    if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream (image, stream))
    {
        std::cerr << "could not write " << out.getFullPathName() << "\n";
        return 1;
    }

    std::cout << "wrote " << out.getFullPathName() << " (" << size << " px)\n";
    return 0;
}
