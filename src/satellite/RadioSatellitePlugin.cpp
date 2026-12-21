// Plugin entry for the BuzzRigRadio satellite (VST3 / AU / Standalone).
#include "satellite/RadioSatelliteProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new buzzrig::satellite::RadioSatelliteProcessor(); }
