// FH Dual Delay: Wörterbuch Englisch/Deutsch (Schlüssel, Englisch, Deutsch). Anleitung: FH Kit\I18N.md.
// Preset-Namen: Schlüssel = bisheriger deutscher Name (steht so in gespeicherten Projekten), nie ändern.
#include "PbI18n.h"

const pb::i18n::Table& pb::i18n::pluginStrings()
{
    static const Table table {
        // Parameter
        { "param.timeL",     "Time L",     "Zeit L" },
        { "param.divisionL", "Division L", "Takt L" },
        { "param.timeR",     "Time R",     "Zeit R" },
        { "param.divisionR", "Division R", "Takt R" },
        { "param.feedback",  "Feedback",   "Feedback" },
        { "param.tone",      "Tone",       "Tone" },
        { "param.crosstalk", "Crosstalk",  "Crosstalk" },
        { "param.mix",       "Mix",        "Mix" },
        { "param.link",      "Link",       "Kopplung" },
        { "param.ratio",     "Ratio",      "Ratio" },
        { "param.spread",    "Spread",     "Spread" },
        { "param.duck",      "Duck",       "Duck" },

        // Auswahl (Notenwerte sind in beiden Sprachen gleich)
        { "choice.division.free", "Free", "Frei" },

        // Werks-Presets (Kategorien Gesang, Raum, Kreativ kommen aus dem Kit; "Synth" ist in beiden Sprachen gleich)
        { "Breiter Slapback",     "Wide Slapback",         "Breiter Slapback" },
        { "Achtel/Punktiert",     "Eighth/Dotted",         "Achtel/Punktiert" },
        { "Haas-Echo",            "Haas Echo",             "Haas-Echo" },
        { "Reflexionen",          "Reflections",           "Reflexionen" },
        { "Sechzehntel versetzt", "Offset Sixteenths",     "Sechzehntel versetzt" },
        { "Triolen gegen Achtel", "Triplets vs. Eighths",  "Triolen gegen Achtel" },
        { "Fünf gegen Vier",      "Five Against Four",     "Fünf gegen Vier" },
        { "Mittig gestapelt",     "Stacked Center",        "Mittig gestapelt" },
        { "Dub-Kreuz",            "Dub Cross",             "Dub-Kreuz" },
        { "Taumeln",              "Tumble",                "Taumeln" },
    };
    return table;
}
