#include <JuceHeader.h>
#include "MainComponent.h"

//==============================================================================
// NuFinish is designed at a fixed 2048 x 1152 (the approved stills are
// 2096 x 1184, the same 16:9.07 family). The window opens at the largest
// size that fits inside 92% of the primary display's work area and the
// face is scaled proportionally — never cropped or reflowed (the
// NuConsole window pattern, kept so the approved look is exact at any
// screen size).
namespace
{
constexpr int designWidth  = 2048;
constexpr int designHeight = 1152;

class ScaledContentComponent : public juce::Component
{
public:
    ScaledContentComponent()
    {
        board = std::make_unique<MainComponent>();
        addAndMakeVisible (*board);
    }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0a0a0b)); }
    void resized() override
    {
        const auto bounds = getLocalBounds();
        if (bounds.isEmpty()) return;
        const double scale = juce::jmin ((double) bounds.getWidth()  / (double) designWidth,
                                         (double) bounds.getHeight() / (double) designHeight);
        const int scaledW = (int) std::floor (designWidth  * scale);
        const int scaledH = (int) std::floor (designHeight * scale);
        const int x = (bounds.getWidth()  - scaledW) / 2;
        const int y = (bounds.getHeight() - scaledH) / 2;
        board->setTransform (juce::AffineTransform::scale ((float) scale));
        board->setBounds (x, y, designWidth, designHeight);
    }
private:
    std::unique_ptr<MainComponent> board;
};
} // namespace

class NuFinishApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "NuFinish"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise (const juce::String&) override
    {
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
    }
    void shutdown() override { mainWindow = nullptr; }
    void systemRequestedQuit() override { quit(); }

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (juce::String name)
            : DocumentWindow (name, juce::Colour (0xff0a0a0b), DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new ScaledContentComponent(), true);
            auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            auto area = display != nullptr ? display->userArea : juce::Rectangle<int> (0, 0, 1600, 900);
            const int w = juce::jmin ((int) (area.getWidth() * 0.92), designWidth);
            const int h = (int) ((double) w * designHeight / designWidth);
            const int hh = juce::jmin (h, (int) (area.getHeight() * 0.92));
            const int ww = (int) ((double) hh * designWidth / designHeight);
            setSize (ww, hh);
            centreWithSize (getWidth(), getHeight());
            setResizable (true, true);
            setResizeLimits (768, 432, 4096, 2304);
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
};

START_JUCE_APPLICATION (NuFinishApplication)
