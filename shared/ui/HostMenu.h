#pragma once
// Right-click on any automatable control -> the HOST's menu for that parameter.
//
// Why: in FL Studio the user otherwise has to touch a knob, then go to FL's "Tools > Last tweaked" or the plugin
// menu's "Multilink to controllers". VST3 lets a plugin ask the host for its per-parameter context menu
// (IComponentHandler3::createContextMenu); JUCE wraps it as AudioProcessorEditor::getHostContext()
// ->getContextMenuForParameter(). In FL this menu holds "Create automation clip", "Link to controller...",
// "Edit events" etc. (FabFilter's VST3 builds show the same menu in FL). VST2/standalone/tests: no host context,
// so nothing changes there: the control keeps whatever right-click did before.
//
// We show the host's items through getEquivalentPopupMenu() (a JUCE PopupMenu drawn by our LookAndFeel), as
// JUCE's own DSPModulePluginDemo does. That way a control that already had its own right-click menu (remove a
// modulator, Maya's routes...) keeps those items on top, and the host's items follow below one header.
// If the host only offers its native menu (equivalent menu empty), we ask it to draw that instead.
//
// How to use:
//   - Plain JUCE controls: declare them as pvst::HostSlider / HostComboBox / HostTextButton / HostToggleButton
//     (or pvst::WithHostMenu<AnyComponent>) and call setHostParam (param). Right-click then opens the host menu
//     and never reaches the control (no accidental right-drag / toggle / gesture left open).
//   - Custom controls: in mouseDown, `if (e.mods.isPopupMenu() && pvst::showParamMenu (*this, param, ownMenu)) return;`
//     where ownMenu holds the control's own right-click items (with actions, or with IDs + onOwnResult).
#include <juce_audio_processors/juce_audio_processors.h>

namespace pvst
{
/// The host context of the editor that (directly or indirectly) contains `c`, or nullptr (standalone, VST2, tests).
inline juce::AudioProcessorEditorHostContext* hostContextFor (juce::Component* c)
{
    for (auto* p = c; p != nullptr; p = p->getParentComponent())
        if (auto* ed = dynamic_cast<juce::AudioProcessorEditor*> (p))
            return ed->getHostContext();
    return nullptr;
}

/// True if the host offers a parameter menu here (lets a control decide whether right-click is "taken").
inline bool hostOffersParamMenu (juce::Component& c) { return hostContextFor (&c) != nullptr; }

/// The host's items for parameter `p` as a JUCE PopupMenu (empty: no host menu, or the host only draws it natively).
/// The items keep the host's menu object alive themselves, so the returned menu can be shown later.
inline juce::PopupMenu hostItemsFor (juce::Component& c, const juce::AudioProcessorParameter* p)
{
    if (p != nullptr)
        if (auto* ctx = hostContextFor (&c))
            if (auto host = ctx->getContextMenuForParameter (p))
                return host->getEquivalentPopupMenu();
    return {};
}

/// Tests only: when set, a finished menu is handed here instead of being shown (a headless X server can't open
/// popup windows). Lets tests check which items a right-click would show.
inline std::function<void (const juce::PopupMenu&)>& menuHookForTests()
{
    static std::function<void (const juce::PopupMenu&)> hook;
    return hook;
}

inline juce::String hostMenuHeader()
{
    const juce::String hostName (juce::PluginHostType().getHostDescription()); // "FL Studio", "Unknown"...
    return hostName == "Unknown" ? juce::String ("Host / automation") : hostName;
}

/// Shows the right-click menu for parameter `p` on control `c`: the control's own items first (`own`, may be empty),
/// then the host's items for that parameter. `onOwnResult` gets the ID of a chosen own item that has an ID
/// (items with an action run that action instead). Returns false if there was nothing to show (no host menu and no
/// own items): the caller then falls back to its old behaviour.
inline bool showParamMenu (juce::Component& c, const juce::AudioProcessorParameter* p,
                           juce::PopupMenu own = {}, std::function<void (int)> onOwnResult = {})
{
    std::unique_ptr<juce::HostProvidedContextMenu> host;
    if (p != nullptr)
        if (auto* ctx = hostContextFor (&c))
            host = ctx->getContextMenuForParameter (p);

    juce::PopupMenu hostItems;
    if (host != nullptr) hostItems = host->getEquivalentPopupMenu();

    if (hostItems.getNumItems() == 0 && own.getNumItems() == 0)
    {
        // Host has a menu but only draws it natively (or none at all).
        if (host == nullptr) return false;
        juce::AudioProcessorEditor* ed = c.findParentComponentOfClass<juce::AudioProcessorEditor>();
        if (auto* self = dynamic_cast<juce::AudioProcessorEditor*> (&c)) ed = self;
        if (ed == nullptr) return false;
        host->showNativeMenu (ed->getLocalPoint (nullptr, juce::Desktop::getMousePosition()));
        return true;
    }

    juce::PopupMenu menu (std::move (own));
    if (hostItems.getNumItems() > 0)
    {
        if (menu.getNumItems() > 0)
        {
            menu.addSeparator();
            menu.addSectionHeader (hostMenuHeader());
        }
        for (juce::PopupMenu::MenuItemIterator it (hostItems); it.next();)
            menu.addItem (it.getItem());
    }
    if (auto& hook = menuHookForTests()) { hook (menu); return true; }
    juce::Component::SafePointer<juce::Component> safe (&c);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&c).withMousePosition(),
                        [safe, cb = std::move (onOwnResult)] (int r) {
                            // Host items carry their own action (ID -1); only positive IDs are ours.
                            if (safe != nullptr && r > 0 && cb) cb (r);
                        });
    return true;
}

/// For a control that moves SEVERAL parameters (a hole in Vortex's field = pitch + channel, an EQ node, an
/// envelope corner...): own items first, then one host submenu per parameter ("Pitch" > Create automation clip...).
/// Returns false if there is nothing to show.
inline bool showMultiParamMenu (juce::Component& c,
                                const std::vector<std::pair<juce::String, const juce::AudioProcessorParameter*>>& params,
                                juce::PopupMenu own = {}, std::function<void (int)> onOwnResult = {})
{
    if (params.size() == 1) return showParamMenu (c, params.front().second, std::move (own), std::move (onOwnResult));
    juce::PopupMenu menu (std::move (own));
    bool header = false;
    for (auto& [name, p] : params)
    {
        auto items = hostItemsFor (c, p);
        if (items.getNumItems() == 0) continue;
        if (! header)
        {
            if (menu.getNumItems() > 0) menu.addSeparator();
            menu.addSectionHeader (hostMenuHeader());
            header = true;
        }
        menu.addSubMenu (name, items);
    }
    if (menu.getNumItems() == 0) return false;
    if (auto& hook = menuHookForTests()) { hook (menu); return true; }
    juce::Component::SafePointer<juce::Component> safe (&c);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&c).withMousePosition(),
                        [safe, cb = std::move (onOwnResult)] (int r) { if (safe != nullptr && r > 0 && cb) cb (r); });
    return true;
}

/// Adds "right-click = host parameter menu" to any JUCE component (Slider, ComboBox, Button...). The right-click
/// is swallowed completely (down, drag, up) when the menu is shown, so a Slider doesn't start a right-button drag
/// (which would open an automation gesture in the host) and a Button doesn't toggle.
template <class Base>
class WithHostMenu : public Base
{
public:
    using Base::Base;
    void setHostParam (const juce::AudioProcessorParameter* p) { hostParam = p; }
    const juce::AudioProcessorParameter* getHostParam() const { return hostParam; }

    void mouseDown (const juce::MouseEvent& e) override
    {
        swallowing = e.mods.isPopupMenu() && hostParam != nullptr && this->isEnabled() && showParamMenu (*this, hostParam);
        if (! swallowing) Base::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! swallowing) Base::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (swallowing) { swallowing = false; return; }
        Base::mouseUp (e);
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu() || hostParam == nullptr) Base::mouseDoubleClick (e); }

private:
    const juce::AudioProcessorParameter* hostParam = nullptr;
    bool swallowing = false;
};

using HostSlider = WithHostMenu<juce::Slider>;
using HostComboBox = WithHostMenu<juce::ComboBox>;
using HostTextButton = WithHostMenu<juce::TextButton>;
using HostToggleButton = WithHostMenu<juce::ToggleButton>;
} // namespace pvst
