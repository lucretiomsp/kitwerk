#include "MainComponent.h"
#include "SelfTest.h"

namespace kw
{

class KitwerkApplication  : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override        { return "Kitwerk"; }
    const juce::String getApplicationVersion() override     { return ProjectInfo::versionString; }
    bool moreThanOneInstanceAllowed() override              { return true; }

    void initialise (const juce::String&) override
    {
        // --selftest <empty folder> [kit.eldrum]: checks on a made-up card, results on stdout, plus a picture of the window
        const auto args = getCommandLineParameterArray();

        if (args.size() >= 2 && args[0] == "--selftest")
        {
            const auto here = juce::File::getCurrentWorkingDirectory();
            setApplicationReturnValue (runSelfTest (here.getChildFile (args[1]), args.size() > 2 ? here.getChildFile (args[2]) : juce::File()));
            quit();
            return;
        }

        juce::PropertiesFile::Options options;
        options.applicationName = "Kitwerk";
        options.folderName = "Kitwerk";
        options.filenameSuffix = "settings";
        options.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (options);
        window = std::make_unique<Window> (settings.get());
    }

    void shutdown() override
    {
        window.reset();
        settings.reset();
    }

    void systemRequestedQuit() override
    {
        if (window != nullptr)
            window->getMain().ifDiscardable ([] { quit(); });
        else
            quit();
    }

private:
    class Window  : public juce::DocumentWindow
    {
    public:
        explicit Window (juce::PropertiesFile* s)
            : juce::DocumentWindow ("Kitwerk", Palette::panel, juce::DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            auto main = std::make_unique<MainComponent> (s);
            main->getSession().player.open();
            setContentOwned (main.release(), true);
            setResizable (true, false);
            setResizeLimits (900, 640, 4000, 3000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
            getMain().grabKeyboardFocus();
        }

        MainComponent& getMain()                { return *dynamic_cast<MainComponent*> (getContentComponent()); }
        void closeButtonPressed() override      { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<Window> window;
};

} // namespace kw

START_JUCE_APPLICATION (kw::KitwerkApplication)
