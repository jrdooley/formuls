// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2014-2026 James Dooley (aka formuls)

/*
 * InstallToDisk.h
 *
 * One place to ask "is this the live USB stick, and can it install itself?",
 * shared by the code that wires the GUI's request (MainComponent) and the code
 * that serves the GUI (EmbeddedGuiServer). The same split as PowerOff.h.
 *
 * Installing is an appliance feature, and only of the appliance booted from
 * its USB stick. The app never touches a disk itself: it creates
 * /run/formuls-ctl/install, and a root-side systemd path unit in the
 * formuls-embedded overlay (formuls-install.path) runs formuls-install-to-disk
 * in its automatic mode. That unit writes its progress, one line at a time,
 * to /run/formuls-ctl/install-status, which the app relays to the GUI.
 *
 * Whether to show the control at all is decided by the overlay, not here: at
 * boot formuls-live-usb.service creates /run/formuls-ctl/live-usb when the
 * root filesystem is on a USB or removable disk. An installed system boots
 * from its internal disk, so the marker is never made there and the INSTALL
 * modal is hidden -- which is the point: once installed, the button has
 * nothing to do. The marker lives on tmpfs, so it cannot be copied onto the
 * internal disk by the install itself.
 */

#pragma once

#include <JuceHeader.h>

namespace formuls
{
namespace installtodisk
{

/** The id of the GUI's INSTALL modal in gui/_main.json. Hidden by the GUI
    server when isAvailable() is false. */
static constexpr const char* guiWidgetId = "installmodal";

/** Where the status line goes in the GUI: the text widget inside the modal. */
static constexpr const char* statusAddress = "/installstatus";

/** How long the button must be held before the install starts. It erases the
    internal disk, so a stray touch must not be enough. */
static constexpr int holdMilliseconds = 3000;

/** The directory the trigger, marker and status files live in.

    FORMULS_INSTALL_DIR overrides it, so the whole route can be exercised --
    and this header's answer flipped -- on a machine with no disk to lose. */
inline juce::File controlDirectory()
{
    return juce::File (juce::SystemStats::getEnvironmentVariable (
                           "FORMULS_INSTALL_DIR", "/run/formuls-ctl"));
}

/** The file whose creation asks root to install onto the internal disk. */
inline juce::File triggerFile()   { return controlDirectory().getChildFile ("install"); }

/** The installer's progress, one line, rewritten as it goes. */
inline juce::File statusFile()    { return controlDirectory().getChildFile ("install-status"); }

/** Present only when booted from the live USB stick. */
inline juce::File markerFile()    { return controlDirectory().getChildFile ("live-usb"); }

/** True on the live USB stick, false on an installed system and on every
    desktop build. */
inline bool isAvailable()
{
    return markerFile().existsAsFile();
}

namespace detail
{
    // The widget with this id anywhere in a parsed layout, or null. Children
    // live under "widgets" and "tabs"; the root keeps its tabs under
    // "content".
    inline juce::DynamicObject* findWidget (const juce::var& node, const juce::String& id)
    {
        if (auto* object = node.getDynamicObject())
        {
            if (object->getProperty ("id").toString() == id)
                return object;

            for (auto* key : { "content", "widgets", "tabs" })
                if (object->hasProperty (key))
                    if (auto* found = findWidget (object->getProperty (key), id))
                        return found;

            return nullptr;
        }

        if (auto* array = node.getArray())
            for (auto& child : *array)
                if (auto* found = findWidget (child, id))
                    return found;

        return nullptr;
    }
}

/** Hides the INSTALL modal in a parsed gui/_main.json and moves POWER OFF
    into its slot, so an installed machine shows the RESET tab it always
    did rather than one with a hole at the end of the row. Returns true if
    the modal was found. Used by both GUI servers: the in-process one
    (EmbeddedGuiServer) and the node one (OpenStageControlProcess), which
    is what the uxlog build runs. */
inline bool hideInSession (const juce::var& session, const juce::String& powerOffId)
{
    auto* install = detail::findWidget (session, guiWidgetId);

    if (install == nullptr)
        return false;

    install->setProperty ("visible", false);

    if (auto* powerOff = detail::findWidget (session, powerOffId))
        powerOff->setProperty ("left", install->getProperty ("left"));

    return true;
}

} // namespace installtodisk
} // namespace formuls
