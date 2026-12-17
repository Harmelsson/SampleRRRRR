// The plugin entry point of MAYA EAR (kept out of EarProcessor.cpp so the test app, which also contains
// Maya's entry point, can compile the Ear's code too).
#include "EarProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EarProcessor(); }
