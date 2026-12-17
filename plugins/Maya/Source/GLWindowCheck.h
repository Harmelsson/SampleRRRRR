#pragma once
// Maya — a sanity check of the OpenGL window's real size (Windows).
//
// Why: JUCE draws an OpenGL component through its own child window (HWND). When the plugin window moves
// to a screen with a different scale (125 % laptop -> 100 % monitor), that child window can keep the old
// scale: the picture then covers part of the panel and stale copies of old frames stay around (user
// 2026-12-17, second screen). The editor compares this real size with the size it should have and, if
// they disagree, re-creates the GL window (detach + attach).
namespace maya
{
/// Client size (physical pixels) of the window the current GL context draws into. Call on the GL thread.
/// Returns false where it can't be measured (not Windows, no context).
bool currentGLWindowSize (int& width, int& height);
}
