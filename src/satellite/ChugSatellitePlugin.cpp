// Plugin entry for the BuzzRigChug satellite (VST3 / AU / Standalone; CLAP is wired later on the same sources).
#include "satellite/ChugSatelliteEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new buzzrig::satellite::ChugSatelliteProcessor(); }
