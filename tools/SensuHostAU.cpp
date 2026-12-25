// SensuHost, macOS only: what JUCE's Audio Unit hosting does not hand on to a hosted Audio Unit, done on the Audio Unit
// itself. "--reset": the hosted instance keeps AudioProcessor::reset(), which does nothing; JUCE's Audio Unit wrapper hands
// AudioUnitReset to the plug-in's reset(). "--realtime" or not: the property a host sets for an offline bounce.
// Kept apart from SensuHost.cpp so that the Audio Toolbox headers do not meet JUCE's names there.
#include <AudioToolbox/AudioToolbox.h>

int sensuHostResetAudioUnit (void* audioUnit)
{
    return (int) AudioUnitReset (static_cast<AudioUnit> (audioUnit), kAudioUnitScope_Global, 0);
}

int sensuHostSetAudioUnitOffline (void* audioUnit, bool offline)
{
    const UInt32 value = offline ? 1 : 0;
    return (int) AudioUnitSetProperty (static_cast<AudioUnit> (audioUnit), kAudioUnitProperty_OfflineRender, kAudioUnitScope_Global, 0, &value, sizeof (value));
}
