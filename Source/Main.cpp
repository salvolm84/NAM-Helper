#include <juce_gui_basics/juce_gui_basics.h>

#include "MainComponent.h"
#include "UI/Theme.h"

class NamHelperApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override             { return getCommandLineParameters().contains ("--snapshot="); }

    void initialise (const juce::String& commandLine) override
    {
        mainWindow = std::make_unique<MainWindow> (getApplicationName());

        // Developer aid: --snapshot=/path/out.png [--tab=1] [--settings] renders the UI to a PNG and quits.
        const auto args = juce::StringArray::fromTokens (commandLine, true);
        for (auto& a : args)
            if (a.startsWith ("--snapshot="))
                snapshotTo (juce::File (a.fromFirstOccurrenceOf ("=", false, false).unquoted()),
                            args.contains ("--tab=1") ? 1 : 0, args.contains ("--settings"),
                            args.contains ("--editor"), args.contains ("--demo"),
                            args.contains ("--analysis") ? 0 : args.contains ("--analysis-file") ? 1 : -1);
    }

    void snapshotTo (const juce::File& file, int tab, bool settings, bool editor, bool demo, int analysisDemo)
    {
        auto* main = dynamic_cast<MainComponent*> (mainWindow->getContentComponent());
        if (main == nullptr) return;
        main->showTabForSnapshot (tab, settings, editor, demo, analysisDemo);

        juce::Timer::callAfterDelay (3500, [main, file]
        {
            auto image = main->createComponentSnapshot (main->getLocalBounds(), true, 2.0f);
            juce::FileOutputStream out (file);
            if (out.openedOk()) { out.setPosition (0); out.truncate(); juce::PNGImageFormat().writeImageToStream (image, out); }
            out.flush();
            juce::JUCEApplication::quit();
        });
    }

    void shutdown() override
    {
        mainWindow = nullptr;
    }

    void systemRequestedQuit() override
    {
        auto* main = mainWindow != nullptr ? dynamic_cast<MainComponent*> (mainWindow->getContentComponent()) : nullptr;

        if (main != nullptr && main->isCapturing())
        {
            auto options = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::WarningIcon,
                                                                         "A recording is running",
                                                                         "Quitting now aborts the capture or measurement and nothing will be saved.",
                                                                         "Quit", "Keep capturing", main);
            quitBox = juce::NativeMessageBox::showScopedAsync (options, [] (int result)
            {
                if (result == 1)
                    juce::JUCEApplication::quit();
            });
            return;
        }

        quit();
    }

    void anotherInstanceStarted (const juce::String&) override {}

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : DocumentWindow (name, theme::bg, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (1180, 780, 5000, 4000);
            centreWithSize (getWidth(), getHeight());

            if (auto* main = dynamic_cast<MainComponent*> (getContentComponent()))
                main->fitWindowToScreen();

            setVisible (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
    juce::ScopedMessageBox quitBox;
};

START_JUCE_APPLICATION (NamHelperApplication)
