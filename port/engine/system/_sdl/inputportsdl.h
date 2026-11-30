#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_INPUTPORTSDL_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_INPUTPORTSDL_H

#include "openblood/engine_types.h"

class ZActionManager;
class ZActionMapTree;

// Button prompts. The port shows keyboard and mouse controls while no gamepad is
// connected or the keyboard or mouse was used last (inputpromptsdl.cpp).
bool InputKeyboardPrompts();
// The text a prompt shows for an action or pad button ("[ENTER]") in keyboard
// mode, or 0 to show the pad icon.
const char *InputPromptKeyText(const char *pszAction);
// The pad control bound to an action, skipping the keyboard and mouse half of a
// combined gameplay binding.
const char *InputPromptPadName(const char *pszAction);
// The label of the controller button bound to a PS2 button ("[A]", "[RB]") when the
// button icons are not PlayStation ones, or 0 to show the PS2 glyph.
const char *InputPromptPadLabel(const char *pszPadName);
// The keyboard text or the pad label for an action, or 0 for the PS2 picture.
const char *InputPromptLabel(const char *pszAction);
// The PC version's extra movie skip key (Video.DropVideo, hold(kb,esc)).
bool InputVideoSkipKey();
// Suppresses held movie-skip keys/buttons until released so skipping a movie
// cannot leak ZW_CANCEL / ZW_SELECT into a menu that opens right after it
// (such as M00's TrainingBriefing after M00_Star).
void InputConsumeVideoSkipKey();

// The port can run faster than the PS2's 30 gameplay frames a second. Code that
// moves by a fixed amount each frame multiplies it by this: the part of a 1/30 s
// frame the current frame covers (1 at 30 frames a second, about 0.21 at 144).
float PS2FrameFraction();

// Key bindings (sysinputsdl.cpp): a keyboard key bound in 47's controls; whether
// the disc's bindings are loading; the merge of the disc's pad binding of one of 47's
// actions with the PC version's keyboard or mouse one; the first digital control of a
// device in a binding.
void InputRegisterGameplayKey(int key);
// ZActionMapTree::m_eMods flag of a merged keyboard-and-pad binding
// (PortMergeGameplayBinding, ZActionMapTree::Digital); the game uses bits below it.
enum { PORT_ACTION_COMBINED_INPUT = 64 };
extern bool g_bPortLoadingDiscBindings;
bool PortMergeGameplayBinding(ZActionManager *pManager, ZActionMapTree *previous, ZActionMapTree *&incoming);
bool PortTreeFindDigitalControl(const ZActionMapTree *pTree, int device, int *piControl);
// The PC version's key rebinding (pc_mouse): whether a binding holds a device's
// digital control, and unbinding those controls (they get device -1).
bool PortTreeUsesControl(const ZActionMapTree *pTree, int device, int control);
int PortTreeUnbindControl(ZActionMapTree *pTree, int device, int control);
// Clear Action::instance's disable-input timer and every action node's
// m_fLastFired when ClearTime() resets m_fRealTime to 0 on scene transitions.
void PortActionResetTimers();

#endif
