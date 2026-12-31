#include "Plain.h"

using namespace juce;

namespace
{
String capital (const String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }

// What a finding does, to be put behind "it". Empty = there's no safe short way to say it.
// travels = the finding describes a setting being turned up, so "less" and "more" are about turning it
String does (const Finding& f, bool travels)
{
    const auto& k = f.kind;
    const auto& e = f.effect;
    const auto& b = f.brief;
    const auto changes = travels || f.text.contains (" drops from "); // a movement that gets weaker isn't "made" by it
    if (k == "compression")
    {
        if (b.startsWith ("Less GR"))          return "compresses less";
        if (b.startsWith ("Drives into the")) return "pushes the sound harder into the " + String (b.contains ("limiter") ? "limiter" : "compressor");
        return e == "limiting" ? "holds the sound at a set level" : "brings loud and quiet parts closer together";
    }
    if (k == "volume")
    {
        if (b.startsWith ("quiet parts +")) return "lifts the quiet parts";
        if (b.endsWith (" gain"))           return b.startsWithChar ('-') ? "turns the sound down" : "turns the sound up";
        return {};
    }
    if (k == "gate")        return b.startsWith ("Less") ? "holds quiet sound down less" : "turns quiet sound down even more";
    if (k == "distortion")  return e == "distortion" ? "adds distortion" : e == "less distortion" ? "lowers the distortion" : String();
    if (k == "rough")       return b.startsWith ("Less") ? "lowers the tones that don't fit the note being played" : "adds tones that don't fit the note being played";
    if (k == "tone")
    {
        if (e == "band-pass filter") return "lets only a middle range through";
        if (e == "low-pass filter")  return travels ? "changes how much of the highs is removed" : "removes highs";
        if (e == "high-pass filter") return travels ? "changes how much of the lows is removed" : "removes lows";
        if (e == "low shelf")        return "changes how strong the lows are";
        if (e == "high shelf")       return "changes how strong the highs are";
        return "changes the tone";
    }
    if (k == "width")       return e == "stereo widening" ? "makes the sound wider" : e == "stereo narrowing" ? "makes the sound narrower" : String();
    if (k == "balance")     return "changes the balance between left and right";
    if (k == "spread")      return "makes left and right different from each other";
    if (k == "side delay")  return "makes one side arrive a little later";
    if (k == "noise")       return e == "noise" ? "adds noise" : e == "less noise" ? "lowers the noise" : String();
    if (k == "echo")        return ! b.contains (" up to ") ? "changes how loud the repeats are" : "repeats the sound, like an echo";
    if (k == "reverb")      return ! b.contains (" up to ") ? "changes how loud the reverb is" : "adds reverb, like the sound of a room";
    if (k == "echo length")   return "changes the time between the sound and its repeat";
    if (k == "echo count")    return b.startsWith ("More") ? "gives more repeats" : "gives fewer repeats";
    if (k == "reverb length") return "changes how long the reverb lasts";
    if (k == "trem")        return changes ? "changes how much the volume moves up and down" : "makes the volume go up and down";
    if (k == "pan")         return changes ? "changes how much the sound moves between left and right" : "moves the sound between left and right by itself";
    if (k == "sweep")       return changes ? "changes how much the tone moves by itself" : "makes the tone move by itself";
    if (k == "wobble")      return changes ? "changes how much the pitch wobbles" : "makes the pitch wobble";
    if (k == "speed")       return "changes how fast the movement goes";
    if (k == "attack")      return "changes how quickly the effect reacts";
    if (k == "release")     return "changes how quickly the effect lets go";
    if (k == "delay")       return "makes the sound come out later";
    return {};
}

// The one or two main things, in the order the scan ranked them
StringArray mainThings (const std::vector<Finding>& findings, bool travels)
{
    StringArray a;
    for (auto& f : findings)
    {
        if (f.tiny || a.size() >= 2) continue;
        auto s = does (f, travels);
        if (s.isEmpty() || a.contains (s)) continue;
        // "above 65%", if the finding says where it begins
        if (travels && f.brief.contains ("(above ")) s << " above " << f.brief.fromLastOccurrenceOf ("(above ", false, false).upToFirstOccurrenceOf (")", false, false);
        if (travels && f.brief.contains (", clips above ")) { a.add (s); a.add ("clips above " + f.brief.fromLastOccurrenceOf (", clips above ", false, false)); break; }
        a.add (s);
    }
    return a;
}

String nothing (const std::vector<Finding>& f)
{
    for (auto& i : f)
    {
        if (i.kind == "silence" || i.kind == "silence end") return "no sound comes out";
        if (i.kind == "broken")                             return "the plugin gives faulty sound";
        if (! i.tiny)                                       return "it changes the sound";
    }
    return f.empty() ? "it leaves the sound alone" : "it hardly changes the sound";
}
} // namespace

String Plain::now (const std::vector<Finding>& f)
{
    for (auto& i : f) if (i.kind.startsWith ("silence") || i.kind == "broken") return "Right now " + nothing (f) + ".";
    const auto things = mainThings (f, false);
    return "Right now " + (things.isEmpty() ? nothing (f) : "it " + things[0]) + ".";
}

String Plain::setting (const ScanResult& r, const SettingExplanation& k)
{
    // Lines that are plain already
    if (k.glance == "Dry/wet: blends in the whole effect") return "Blends the untouched sound with the whole effect.";
    if (k.glance == "Turns the whole effect on or off" || k.glance == "No effect found with these tests") return k.glance + ".";
    if (k.glance == "Only tiny changes")       return "Only tiny changes found.";
    if (k.glance.startsWith ("Not measured"))  return "This one couldn't be measured.";

    const auto& info = r.settings[(size_t) k.setting];
    if (info.isSwitch && info.positions.size() > 2) return "What it does depends on its position.";
    const auto things = mainThings (k.findings, ! info.isSwitch);
    if (things.isEmpty()) return "Changes the sound.";
    String s = info.isSwitch ? "At \"" + info.texts.back() + "\" it " + things[0] + "." : capital (things[0]) + ".";
    if (things.size() > 1) s << " It also " << things[1] << ".";
    return s;
}
