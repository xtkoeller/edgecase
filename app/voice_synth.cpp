#include "app/voice_synth.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace edgecase::app {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kInvSr = 1.0f / static_cast<float>(VoiceSynth::kSampleRate);

struct PhonemeSeg {
    uint16_t duration_ms;
    float voiced_gain;
    float noise_gain;
    float noise_hz;
    float f0_start;
    float f0_end;
    float f1_hz;
    float f1_q;
    float f2_hz;
    float f2_q;
    float f3_hz;
    float f3_q;
};

// Expressive, drawn-out arena announcer formant scripts (unity-gain TPT SVF vocoder).
// "FIIIIIGHT!" — crisp /f/ -> heroic drawn-out /a/ swell -> dramatic /I/ drop -> /t/
constexpr PhonemeSeg kScriptFight[] = {
    {65u,  0.00f, 0.30f, 3200.0f, 130.0f, 132.0f, 520.0f, 4.5f, 1350.0f, 5.5f, 2480.0f, 6.0f},
    {210u, 0.98f, 0.02f, 3000.0f, 132.0f, 150.0f, 735.0f, 5.2f, 1120.0f, 6.2f, 2460.0f, 6.5f},
    {210u, 0.90f, 0.02f, 3000.0f, 150.0f, 106.0f, 395.0f, 5.5f, 2040.0f, 6.8f, 2580.0f, 6.8f},
    {30u,  0.00f, 0.00f, 3400.0f, 106.0f, 104.0f, 410.0f, 4.5f, 1800.0f, 5.5f, 2500.0f, 6.0f},
    {42u,  0.00f, 0.32f, 3600.0f, 104.0f, 102.0f, 420.0f, 4.5f, 1850.0f, 5.5f, 2550.0f, 6.0f},
    {140u, 0.00f, 0.00f, 3200.0f, 102.0f, 102.0f, 420.0f, 4.5f, 1800.0f, 5.5f, 2500.0f, 6.0f},
};

// "KAAAAY... OOOOOH!" — /k/ -> drawn-out /eI/ -> dramatic beat -> booming drawn-out /oU/
constexpr PhonemeSeg kScriptKO[] = {
    {30u,  0.00f, 0.36f, 2650.0f, 136.0f, 136.0f, 460.0f, 4.8f, 1850.0f, 6.0f, 2480.0f, 6.2f},
    {170u, 0.98f, 0.02f, 2800.0f, 136.0f, 154.0f, 520.0f, 5.4f, 1920.0f, 6.6f, 2520.0f, 6.6f},
    {130u, 0.88f, 0.01f, 2800.0f, 154.0f, 142.0f, 385.0f, 5.5f, 2110.0f, 6.8f, 2600.0f, 6.8f},
    {60u,  0.00f, 0.00f, 2600.0f, 138.0f, 136.0f, 500.0f, 4.8f, 1080.0f, 5.5f, 2380.0f, 6.0f},
    {240u, 1.00f, 0.01f, 2400.0f, 140.0f, 118.0f, 510.0f, 5.5f, 890.0f,  6.5f, 2380.0f, 6.5f},
    {190u, 0.78f, 0.00f, 2400.0f, 118.0f, 94.0f,  345.0f, 5.6f, 830.0f,  6.5f, 2280.0f, 6.5f},
    {120u, 0.00f, 0.00f, 2400.0f, 94.0f,  94.0f,  345.0f, 4.5f, 830.0f,  5.5f, 2280.0f, 6.0f},
};

// "FIIIINAL... TWOOOO!" — drawn-out /aI/ -> /n@l/ -> dramatic beat -> huge /u/ exclamation
constexpr PhonemeSeg kScriptFinalTwo[] = {
    {58u,  0.00f, 0.30f, 3200.0f, 132.0f, 132.0f, 500.0f, 4.6f, 1400.0f, 5.5f, 2480.0f, 6.0f},
    {155u, 0.96f, 0.02f, 3000.0f, 132.0f, 146.0f, 725.0f, 5.2f, 1140.0f, 6.2f, 2460.0f, 6.4f},
    {115u, 0.88f, 0.01f, 3000.0f, 146.0f, 130.0f, 400.0f, 5.4f, 2020.0f, 6.6f, 2560.0f, 6.6f},
    {55u,  0.58f, 0.00f, 2400.0f, 128.0f, 124.0f, 310.0f, 5.0f, 1320.0f, 5.8f, 2400.0f, 6.0f},
    {85u,  0.80f, 0.01f, 2600.0f, 124.0f, 118.0f, 510.0f, 5.0f, 1350.0f, 6.0f, 2440.0f, 6.2f},
    {65u,  0.66f, 0.00f, 2400.0f, 118.0f, 116.0f, 360.0f, 5.0f, 1020.0f, 6.0f, 2400.0f, 6.2f},
    {60u,  0.00f, 0.00f, 3200.0f, 138.0f, 138.0f, 360.0f, 4.5f, 1020.0f, 5.5f, 2380.0f, 6.0f},
    {32u,  0.00f, 0.34f, 3500.0f, 142.0f, 142.0f, 340.0f, 4.8f, 1480.0f, 5.8f, 2460.0f, 6.0f},
    {310u, 1.00f, 0.01f, 2600.0f, 144.0f, 100.0f, 325.0f, 5.6f, 880.0f,  6.8f, 2280.0f, 6.5f},
    {120u, 0.00f, 0.00f, 2600.0f, 100.0f, 100.0f, 325.0f, 4.5f, 880.0f,  5.5f, 2280.0f, 6.0f},
};

// "LAAAAST... LIIIIFE!" — crisp open vowels (zero double-sibilant blur!)
constexpr PhonemeSeg kScriptLastLife[] = {
    {65u,  0.70f, 0.00f, 2600.0f, 130.0f, 134.0f, 365.0f, 5.0f, 1080.0f, 6.0f, 2420.0f, 6.2f},
    {195u, 0.98f, 0.02f, 3000.0f, 134.0f, 146.0f, 660.0f, 5.4f, 1740.0f, 6.5f, 2440.0f, 6.4f},
    {68u,  0.00f, 0.32f, 4050.0f, 134.0f, 132.0f, 420.0f, 4.5f, 1680.0f, 5.5f, 2550.0f, 6.0f},
    {26u,  0.00f, 0.28f, 3500.0f, 132.0f, 132.0f, 420.0f, 4.5f, 1680.0f, 5.5f, 2550.0f, 6.0f},
    {56u,  0.00f, 0.00f, 3000.0f, 136.0f, 136.0f, 370.0f, 4.6f, 1120.0f, 5.5f, 2420.0f, 6.0f},
    {65u,  0.72f, 0.00f, 2600.0f, 138.0f, 142.0f, 365.0f, 5.0f, 1080.0f, 6.0f, 2420.0f, 6.2f},
    {195u, 1.00f, 0.02f, 3000.0f, 142.0f, 152.0f, 735.0f, 5.3f, 1120.0f, 6.3f, 2460.0f, 6.5f},
    {185u, 0.90f, 0.02f, 3000.0f, 152.0f, 110.0f, 395.0f, 5.5f, 2030.0f, 6.8f, 2580.0f, 6.8f},
    {72u,  0.00f, 0.30f, 3250.0f, 108.0f, 104.0f, 420.0f, 4.5f, 1600.0f, 5.5f, 2480.0f, 6.0f},
    {120u, 0.00f, 0.00f, 2800.0f, 104.0f, 104.0f, 420.0f, 4.5f, 1500.0f, 5.5f, 2450.0f, 6.0f},
};

// "GAAAAME!" — bold voiced /g/ -> drawn-out booming /eI/ -> resonant warm /m/ fade
constexpr PhonemeSeg kScriptGame[] = {
    {36u,  0.56f, 0.24f, 2200.0f, 136.0f, 140.0f, 370.0f, 4.8f, 1920.0f, 6.0f, 2480.0f, 6.2f},
    {220u, 1.00f, 0.02f, 2800.0f, 140.0f, 150.0f, 520.0f, 5.4f, 1900.0f, 6.6f, 2500.0f, 6.6f},
    {195u, 0.90f, 0.01f, 2800.0f, 150.0f, 114.0f, 395.0f, 5.5f, 2070.0f, 6.8f, 2580.0f, 6.8f},
    {225u, 0.60f, 0.00f, 2200.0f, 114.0f, 90.0f,  295.0f, 5.2f, 1060.0f, 6.0f, 2340.0f, 6.2f},
    {145u, 0.00f, 0.00f, 2200.0f, 90.0f,  90.0f,  295.0f, 4.5f, 1060.0f, 5.5f, 2340.0f, 6.0f},
};

// Snappy 3-2-1 countdown announcer scripts (~380-430 ms each so 1 Hz ticks never collide)
// "THREE!" — /T/ -> /r/ -> bright /i/
constexpr PhonemeSeg kScriptThree[] = {
    {48u,  0.00f, 0.30f, 3600.0f, 128.0f, 130.0f, 420.0f, 4.5f, 1650.0f, 5.6f, 2500.0f, 6.0f},
    {62u,  0.72f, 0.02f, 2600.0f, 130.0f, 138.0f, 440.0f, 5.0f, 1320.0f, 6.0f, 1820.0f, 6.4f},
    {240u, 0.98f, 0.01f, 2800.0f, 138.0f, 116.0f, 290.0f, 5.5f, 2280.0f, 6.8f, 2920.0f, 6.8f},
    {80u,  0.00f, 0.00f, 2600.0f, 116.0f, 116.0f, 290.0f, 4.5f, 2200.0f, 5.5f, 2800.0f, 6.0f},
};

// "TWO!" — crisp /t/ -> bold rounded /u/
constexpr PhonemeSeg kScriptTwo[] = {
    {34u,  0.00f, 0.34f, 3500.0f, 136.0f, 138.0f, 350.0f, 4.6f, 1480.0f, 5.8f, 2460.0f, 6.0f},
    {280u, 1.00f, 0.01f, 2400.0f, 140.0f, 108.0f, 320.0f, 5.5f, 880.0f,  6.8f, 2280.0f, 6.5f},
    {85u,  0.00f, 0.00f, 2400.0f, 108.0f, 108.0f, 320.0f, 4.5f, 880.0f,  5.5f, 2280.0f, 6.0f},
};

// "ONE!" — glide /w/ -> open /V/ -> resonant /n/
constexpr PhonemeSeg kScriptOne[] = {
    {58u,  0.76f, 0.00f, 2200.0f, 142.0f, 148.0f, 310.0f, 5.0f, 760.0f,  6.2f, 2280.0f, 6.2f},
    {170u, 1.00f, 0.01f, 2600.0f, 148.0f, 156.0f, 660.0f, 5.4f, 1220.0f, 6.4f, 2440.0f, 6.5f},
    {110u, 0.68f, 0.00f, 2200.0f, 156.0f, 118.0f, 305.0f, 5.0f, 1360.0f, 6.0f, 2380.0f, 6.2f},
    {75u,  0.00f, 0.00f, 2200.0f, 118.0f, 118.0f, 305.0f, 4.5f, 1360.0f, 5.5f, 2380.0f, 6.0f},
};

// Signature fighter special & Ultimate formant scripts (scaled by per-fighter VoiceProfile)
// "AE-GIS!" (Vanguard)
constexpr PhonemeSeg kScriptVanguardAegis[] = {
    {135u, 0.96f, 0.01f, 2800.0f, 138.0f, 156.0f, 385.0f, 5.4f, 2180.0f, 6.6f, 2720.0f, 6.6f},
    {45u,  0.60f, 0.16f, 2400.0f, 154.0f, 148.0f, 320.0f, 4.8f, 1980.0f, 6.0f, 2580.0f, 6.2f},
    {125u, 0.88f, 0.02f, 2800.0f, 148.0f, 124.0f, 420.0f, 5.2f, 1920.0f, 6.4f, 2540.0f, 6.4f},
    {72u,  0.00f, 0.28f, 4100.0f, 124.0f, 120.0f, 410.0f, 4.6f, 1780.0f, 5.6f, 2600.0f, 6.0f},
    {85u,  0.00f, 0.00f, 3000.0f, 120.0f, 120.0f, 410.0f, 4.5f, 1700.0f, 5.5f, 2500.0f, 6.0f},
};

// "HY-PER-BEAM!" (Vanguard Ultimate)
constexpr PhonemeSeg kScriptVanguardUltimate[] = {
    {46u,  0.00f, 0.26f, 2500.0f, 138.0f, 142.0f, 660.0f, 4.6f, 1180.0f, 5.8f, 2460.0f, 6.0f},
    {145u, 0.96f, 0.01f, 2800.0f, 142.0f, 160.0f, 730.0f, 5.3f, 1150.0f, 6.4f, 2480.0f, 6.5f},
    {85u,  0.86f, 0.01f, 2800.0f, 160.0f, 148.0f, 395.0f, 5.4f, 2060.0f, 6.6f, 2620.0f, 6.6f},
    {36u,  0.00f, 0.28f, 2100.0f, 142.0f, 140.0f, 490.0f, 4.8f, 1380.0f, 5.8f, 1980.0f, 6.0f},
    {125u, 0.90f, 0.01f, 2400.0f, 140.0f, 134.0f, 480.0f, 5.2f, 1340.0f, 6.2f, 1720.0f, 6.4f},
    {44u,  0.54f, 0.14f, 1900.0f, 138.0f, 146.0f, 310.0f, 4.8f, 1860.0f, 6.0f, 2520.0f, 6.2f},
    {220u, 1.00f, 0.01f, 2600.0f, 146.0f, 152.0f, 285.0f, 5.5f, 2290.0f, 6.8f, 2940.0f, 6.8f},
    {140u, 0.62f, 0.00f, 2200.0f, 152.0f, 110.0f, 290.0f, 5.0f, 1100.0f, 6.0f, 2340.0f, 6.2f},
    {90u,  0.00f, 0.00f, 2200.0f, 110.0f, 110.0f, 290.0f, 4.5f, 1100.0f, 5.5f, 2340.0f, 6.0f},
};

// "PO-WER PUNCH!" (Striker)
constexpr PhonemeSeg kScriptStrikerPowerPunch[] = {
    {34u,  0.00f, 0.30f, 2000.0f, 142.0f, 146.0f, 560.0f, 4.6f, 1060.0f, 5.8f, 2400.0f, 6.0f},
    {130u, 0.96f, 0.01f, 2600.0f, 146.0f, 162.0f, 710.0f, 5.3f, 1090.0f, 6.4f, 2460.0f, 6.4f},
    {95u,  0.84f, 0.01f, 2600.0f, 162.0f, 138.0f, 460.0f, 5.2f, 1320.0f, 6.2f, 1740.0f, 6.2f},
    {40u,  0.00f, 0.00f, 2400.0f, 138.0f, 138.0f, 460.0f, 4.5f, 1300.0f, 5.5f, 2300.0f, 6.0f},
    {32u,  0.00f, 0.32f, 2100.0f, 144.0f, 150.0f, 620.0f, 4.8f, 1180.0f, 5.8f, 2420.0f, 6.0f},
    {145u, 1.00f, 0.01f, 2600.0f, 150.0f, 128.0f, 640.0f, 5.4f, 1240.0f, 6.4f, 2460.0f, 6.4f},
    {74u,  0.00f, 0.32f, 3200.0f, 126.0f, 120.0f, 430.0f, 4.6f, 1820.0f, 5.8f, 2640.0f, 6.2f},
    {85u,  0.00f, 0.00f, 2600.0f, 120.0f, 120.0f, 420.0f, 4.5f, 1700.0f, 5.5f, 2500.0f, 6.0f},
};

// "O-VER-DRIVE!" (Striker Ultimate)
constexpr PhonemeSeg kScriptStrikerUltimate[] = {
    {140u, 0.96f, 0.01f, 2400.0f, 140.0f, 156.0f, 500.0f, 5.4f, 890.0f,  6.5f, 2380.0f, 6.5f},
    {95u,  0.86f, 0.04f, 2800.0f, 156.0f, 146.0f, 480.0f, 5.2f, 1340.0f, 6.2f, 1740.0f, 6.2f},
    {38u,  0.54f, 0.18f, 2400.0f, 146.0f, 152.0f, 450.0f, 4.8f, 1220.0f, 5.8f, 1960.0f, 6.0f},
    {165u, 1.00f, 0.01f, 2800.0f, 152.0f, 168.0f, 740.0f, 5.4f, 1130.0f, 6.5f, 2480.0f, 6.6f},
    {140u, 0.90f, 0.01f, 2800.0f, 168.0f, 120.0f, 390.0f, 5.5f, 2060.0f, 6.8f, 2620.0f, 6.8f},
    {62u,  0.50f, 0.18f, 2900.0f, 120.0f, 112.0f, 380.0f, 4.6f, 1680.0f, 5.8f, 2480.0f, 6.0f},
    {90u,  0.00f, 0.00f, 2600.0f, 112.0f, 112.0f, 380.0f, 4.5f, 1600.0f, 5.5f, 2400.0f, 6.0f},
};

// "BLITZ!" (Blitz)
constexpr PhonemeSeg kScriptBlitzRush[] = {
    {36u,  0.56f, 0.22f, 2100.0f, 146.0f, 154.0f, 360.0f, 4.8f, 1780.0f, 6.0f, 2500.0f, 6.2f},
    {140u, 0.98f, 0.02f, 2900.0f, 154.0f, 168.0f, 410.0f, 5.4f, 2050.0f, 6.6f, 2680.0f, 6.6f},
    {32u,  0.00f, 0.30f, 3600.0f, 142.0f, 138.0f, 400.0f, 4.6f, 1820.0f, 5.6f, 2600.0f, 6.0f},
    {74u,  0.00f, 0.34f, 4350.0f, 136.0f, 132.0f, 420.0f, 4.6f, 1860.0f, 5.6f, 2680.0f, 6.2f},
    {80u,  0.00f, 0.00f, 3200.0f, 132.0f, 132.0f, 420.0f, 4.5f, 1800.0f, 5.5f, 2600.0f, 6.0f},
};

// "OR-BI-TAL!" (Blitz Ultimate)
constexpr PhonemeSeg kScriptBlitzUltimate[] = {
    {155u, 0.96f, 0.01f, 2400.0f, 136.0f, 150.0f, 540.0f, 5.3f, 890.0f,  6.4f, 1720.0f, 6.4f},
    {38u,  0.54f, 0.16f, 2100.0f, 150.0f, 152.0f, 380.0f, 4.8f, 1820.0f, 6.0f, 2520.0f, 6.2f},
    {105u, 0.92f, 0.01f, 2800.0f, 152.0f, 158.0f, 400.0f, 5.4f, 2020.0f, 6.6f, 2640.0f, 6.6f},
    {32u,  0.00f, 0.30f, 3500.0f, 148.0f, 146.0f, 560.0f, 4.6f, 1320.0f, 5.8f, 2440.0f, 6.0f},
    {175u, 0.98f, 0.01f, 2600.0f, 146.0f, 122.0f, 540.0f, 5.3f, 1080.0f, 6.4f, 2420.0f, 6.4f},
    {95u,  0.00f, 0.00f, 2600.0f, 122.0f, 122.0f, 500.0f, 4.5f, 1040.0f, 5.5f, 2400.0f, 6.0f},
};

// "DROP!" (Zephyr)
constexpr PhonemeSeg kScriptZephyrDrop[] = {
    {42u,  0.58f, 0.22f, 2400.0f, 144.0f, 136.0f, 460.0f, 4.8f, 1280.0f, 5.8f, 1880.0f, 6.0f},
    {195u, 1.00f, 0.02f, 2600.0f, 138.0f, 104.0f, 700.0f, 5.4f, 1080.0f, 6.4f, 2440.0f, 6.5f},
    {38u,  0.00f, 0.30f, 2200.0f, 104.0f, 100.0f, 540.0f, 4.6f, 1060.0f, 5.6f, 2380.0f, 6.0f},
    {85u,  0.00f, 0.00f, 2400.0f, 100.0f, 100.0f, 500.0f, 4.5f, 1060.0f, 5.5f, 2380.0f, 6.0f},
};

// "SU-PER-NO-VA!" (Zephyr Ultimate)
constexpr PhonemeSeg kScriptZephyrUltimate[] = {
    {58u,  0.00f, 0.28f, 4100.0f, 138.0f, 142.0f, 340.0f, 4.5f, 1200.0f, 5.5f, 2420.0f, 6.0f},
    {115u, 0.94f, 0.01f, 2400.0f, 142.0f, 152.0f, 325.0f, 5.4f, 920.0f,  6.5f, 2300.0f, 6.4f},
    {30u,  0.00f, 0.28f, 2200.0f, 148.0f, 148.0f, 480.0f, 4.6f, 1360.0f, 5.6f, 1820.0f, 6.0f},
    {95u,  0.86f, 0.01f, 2400.0f, 148.0f, 142.0f, 470.0f, 5.2f, 1340.0f, 6.2f, 1740.0f, 6.2f},
    {50u,  0.66f, 0.00f, 2200.0f, 142.0f, 148.0f, 320.0f, 4.9f, 1220.0f, 6.0f, 2360.0f, 6.2f},
    {155u, 1.00f, 0.01f, 2400.0f, 148.0f, 166.0f, 490.0f, 5.4f, 880.0f,  6.6f, 2340.0f, 6.5f},
    {44u,  0.48f, 0.16f, 2600.0f, 160.0f, 150.0f, 620.0f, 4.8f, 1140.0f, 5.8f, 2440.0f, 6.0f},
    {185u, 0.96f, 0.01f, 2600.0f, 150.0f, 116.0f, 720.0f, 5.3f, 1120.0f, 6.4f, 2460.0f, 6.5f},
    {95u,  0.00f, 0.00f, 2400.0f, 116.0f, 116.0f, 640.0f, 4.5f, 1100.0f, 5.5f, 2400.0f, 6.0f},
};

// "ME-GA-TON!" (Titan)
constexpr PhonemeSeg kScriptTitanMegaton[] = {
    {62u,  0.68f, 0.00f, 2000.0f, 128.0f, 134.0f, 310.0f, 4.9f, 1140.0f, 5.9f, 2300.0f, 6.0f},
    {125u, 0.96f, 0.01f, 2500.0f, 134.0f, 142.0f, 535.0f, 5.4f, 1820.0f, 6.5f, 2480.0f, 6.4f},
    {38u,  0.56f, 0.18f, 2000.0f, 136.0f, 134.0f, 580.0f, 4.8f, 1240.0f, 5.8f, 2360.0f, 6.0f},
    {92u,  0.86f, 0.01f, 2400.0f, 134.0f, 126.0f, 600.0f, 5.2f, 1220.0f, 6.2f, 2380.0f, 6.2f},
    {34u,  0.00f, 0.30f, 3100.0f, 126.0f, 128.0f, 620.0f, 4.6f, 1180.0f, 5.6f, 2400.0f, 6.0f},
    {175u, 1.00f, 0.01f, 2400.0f, 128.0f, 94.0f,  660.0f, 5.5f, 1180.0f, 6.4f, 2400.0f, 6.4f},
    {85u,  0.62f, 0.00f, 2000.0f, 94.0f,  84.0f,  300.0f, 4.9f, 1260.0f, 5.8f, 2300.0f, 6.0f},
    {85u,  0.00f, 0.00f, 2000.0f, 84.0f,  84.0f,  300.0f, 4.5f, 1200.0f, 5.5f, 2300.0f, 6.0f},
};

// "CO-LOS-SUS!" (Titan Ultimate)
constexpr PhonemeSeg kScriptTitanUltimate[] = {
    {36u,  0.00f, 0.30f, 2200.0f, 126.0f, 128.0f, 520.0f, 4.6f, 1080.0f, 5.8f, 2320.0f, 6.0f},
    {110u, 0.90f, 0.01f, 2400.0f, 128.0f, 134.0f, 540.0f, 5.2f, 1080.0f, 6.2f, 2360.0f, 6.2f},
    {52u,  0.70f, 0.00f, 2000.0f, 134.0f, 138.0f, 360.0f, 4.9f, 1020.0f, 5.8f, 2320.0f, 6.0f},
    {185u, 1.00f, 0.01f, 2400.0f, 138.0f, 118.0f, 690.0f, 5.5f, 1040.0f, 6.6f, 2380.0f, 6.5f},
    {58u,  0.00f, 0.28f, 3850.0f, 116.0f, 112.0f, 420.0f, 4.5f, 1520.0f, 5.5f, 2420.0f, 6.0f},
    {135u, 0.88f, 0.01f, 2400.0f, 112.0f, 92.0f,  580.0f, 5.2f, 1160.0f, 6.2f, 2360.0f, 6.2f},
    {62u,  0.00f, 0.28f, 3900.0f, 92.0f,  88.0f,  410.0f, 4.5f, 1560.0f, 5.5f, 2440.0f, 6.0f},
    {90u,  0.00f, 0.00f, 2200.0f, 88.0f,  88.0f,  400.0f, 4.5f, 1500.0f, 5.5f, 2400.0f, 6.0f},
};

// "QUAKE!" (Quake)
constexpr PhonemeSeg kScriptQuakeAnchor[] = {
    {34u,  0.00f, 0.28f, 2200.0f, 128.0f, 132.0f, 340.0f, 4.6f, 840.0f,  5.8f, 2300.0f, 6.0f},
    {64u,  0.76f, 0.00f, 2200.0f, 132.0f, 140.0f, 330.0f, 5.0f, 790.0f,  6.2f, 2280.0f, 6.2f},
    {160u, 1.00f, 0.01f, 2600.0f, 140.0f, 148.0f, 520.0f, 5.4f, 1920.0f, 6.6f, 2520.0f, 6.5f},
    {110u, 0.88f, 0.01f, 2600.0f, 148.0f, 112.0f, 390.0f, 5.4f, 2080.0f, 6.6f, 2600.0f, 6.6f},
    {34u,  0.00f, 0.30f, 2500.0f, 112.0f, 108.0f, 420.0f, 4.6f, 1780.0f, 5.6f, 2480.0f, 6.0f},
    {85u,  0.00f, 0.00f, 2200.0f, 108.0f, 108.0f, 420.0f, 4.5f, 1700.0f, 5.5f, 2400.0f, 6.0f},
};

// "TEC-TO-NIC!" (Quake Ultimate)
constexpr PhonemeSeg kScriptQuakeUltimate[] = {
    {34u,  0.00f, 0.30f, 3400.0f, 134.0f, 138.0f, 530.0f, 4.6f, 1840.0f, 5.8f, 2480.0f, 6.0f},
    {105u, 0.94f, 0.01f, 2600.0f, 138.0f, 144.0f, 535.0f, 5.3f, 1820.0f, 6.4f, 2500.0f, 6.4f},
    {32u,  0.00f, 0.28f, 2800.0f, 140.0f, 138.0f, 540.0f, 4.6f, 1180.0f, 5.6f, 2400.0f, 6.0f},
    {155u, 1.00f, 0.01f, 2500.0f, 138.0f, 152.0f, 680.0f, 5.4f, 1040.0f, 6.5f, 2420.0f, 6.5f},
    {52u,  0.66f, 0.00f, 2200.0f, 152.0f, 142.0f, 305.0f, 4.9f, 1380.0f, 6.0f, 2380.0f, 6.2f},
    {145u, 0.92f, 0.01f, 2600.0f, 142.0f, 104.0f, 400.0f, 5.4f, 1980.0f, 6.6f, 2580.0f, 6.6f},
    {34u,  0.00f, 0.30f, 2600.0f, 104.0f, 100.0f, 420.0f, 4.6f, 1780.0f, 5.6f, 2480.0f, 6.0f},
    {85u,  0.00f, 0.00f, 2200.0f, 100.0f, 100.0f, 420.0f, 4.5f, 1700.0f, 5.5f, 2400.0f, 6.0f},
};

// "PSI-FLASH!" (Esper)
constexpr PhonemeSeg kScriptEsperPsiFlash[] = {
    {56u,  0.00f, 0.28f, 4200.0f, 144.0f, 148.0f, 460.0f, 4.5f, 1680.0f, 5.6f, 2600.0f, 6.0f},
    {115u, 0.96f, 0.01f, 2900.0f, 148.0f, 162.0f, 735.0f, 5.3f, 1140.0f, 6.4f, 2500.0f, 6.5f},
    {75u,  0.86f, 0.01f, 2900.0f, 162.0f, 152.0f, 390.0f, 5.4f, 2080.0f, 6.6f, 2660.0f, 6.6f},
    {52u,  0.00f, 0.28f, 3300.0f, 148.0f, 148.0f, 440.0f, 4.6f, 1420.0f, 5.6f, 2480.0f, 6.0f},
    {160u, 1.00f, 0.01f, 2900.0f, 148.0f, 126.0f, 670.0f, 5.4f, 1760.0f, 6.6f, 2520.0f, 6.6f},
    {76u,  0.00f, 0.30f, 2950.0f, 124.0f, 120.0f, 440.0f, 4.5f, 1820.0f, 5.6f, 2580.0f, 6.0f},
    {85u,  0.00f, 0.00f, 2600.0f, 120.0f, 120.0f, 420.0f, 4.5f, 1700.0f, 5.5f, 2500.0f, 6.0f},
};

// "PSI-BURN!" (Esper)
constexpr PhonemeSeg kScriptEsperPsiBurn[] = {
    {54u,  0.00f, 0.28f, 4200.0f, 144.0f, 148.0f, 460.0f, 4.5f, 1680.0f, 5.6f, 2600.0f, 6.0f},
    {110u, 0.96f, 0.01f, 2900.0f, 148.0f, 160.0f, 735.0f, 5.3f, 1140.0f, 6.4f, 2500.0f, 6.5f},
    {72u,  0.86f, 0.01f, 2900.0f, 160.0f, 150.0f, 390.0f, 5.4f, 2060.0f, 6.6f, 2640.0f, 6.6f},
    {38u,  0.54f, 0.16f, 2100.0f, 146.0f, 148.0f, 490.0f, 4.8f, 1340.0f, 5.8f, 1860.0f, 6.0f},
    {190u, 1.00f, 0.01f, 2500.0f, 148.0f, 120.0f, 480.0f, 5.4f, 1320.0f, 6.4f, 1720.0f, 6.5f},
    {80u,  0.60f, 0.00f, 2200.0f, 120.0f, 108.0f, 305.0f, 5.0f, 1360.0f, 6.0f, 2380.0f, 6.2f},
    {85u,  0.00f, 0.00f, 2200.0f, 108.0f, 108.0f, 305.0f, 4.5f, 1300.0f, 5.5f, 2380.0f, 6.0f},
};

// "PSI-ROCK-ET!" (Esper)
constexpr PhonemeSeg kScriptEsperPsiRocket[] = {
    {52u,  0.00f, 0.28f, 4200.0f, 144.0f, 148.0f, 460.0f, 4.5f, 1680.0f, 5.6f, 2600.0f, 6.0f},
    {105u, 0.94f, 0.01f, 2900.0f, 148.0f, 160.0f, 735.0f, 5.3f, 1140.0f, 6.4f, 2500.0f, 6.5f},
    {65u,  0.84f, 0.01f, 2900.0f, 160.0f, 152.0f, 390.0f, 5.4f, 2060.0f, 6.6f, 2640.0f, 6.6f},
    {48u,  0.72f, 0.02f, 2500.0f, 150.0f, 156.0f, 440.0f, 5.0f, 1320.0f, 6.0f, 1800.0f, 6.2f},
    {135u, 0.98f, 0.01f, 2600.0f, 156.0f, 138.0f, 690.0f, 5.4f, 1080.0f, 6.5f, 2440.0f, 6.5f},
    {28u,  0.00f, 0.26f, 2600.0f, 136.0f, 136.0f, 420.0f, 4.6f, 1780.0f, 5.6f, 2480.0f, 6.0f},
    {95u,  0.88f, 0.01f, 2800.0f, 136.0f, 124.0f, 415.0f, 5.2f, 1940.0f, 6.4f, 2560.0f, 6.4f},
    {36u,  0.00f, 0.30f, 3600.0f, 124.0f, 120.0f, 420.0f, 4.6f, 1820.0f, 5.6f, 2560.0f, 6.0f},
    {80u,  0.00f, 0.00f, 2600.0f, 120.0f, 120.0f, 420.0f, 4.5f, 1700.0f, 5.5f, 2500.0f, 6.0f},
};

// "AS-TRAL STORM!" (Esper Ultimate)
constexpr PhonemeSeg kScriptEsperUltimate[] = {
    {125u, 0.96f, 0.01f, 2800.0f, 144.0f, 156.0f, 665.0f, 5.3f, 1740.0f, 6.4f, 2480.0f, 6.4f},
    {52u,  0.00f, 0.28f, 4100.0f, 152.0f, 150.0f, 420.0f, 4.5f, 1680.0f, 5.5f, 2560.0f, 6.0f},
    {32u,  0.00f, 0.26f, 3400.0f, 150.0f, 152.0f, 460.0f, 4.6f, 1320.0f, 5.8f, 1860.0f, 6.0f},
    {115u, 0.90f, 0.01f, 2600.0f, 152.0f, 146.0f, 580.0f, 5.2f, 1180.0f, 6.2f, 2420.0f, 6.2f},
    {42u,  0.00f, 0.00f, 2600.0f, 144.0f, 144.0f, 480.0f, 4.5f, 1240.0f, 5.5f, 2400.0f, 6.0f},
    {54u,  0.00f, 0.28f, 4100.0f, 144.0f, 148.0f, 420.0f, 4.5f, 1640.0f, 5.5f, 2520.0f, 6.0f},
    {30u,  0.00f, 0.26f, 3300.0f, 148.0f, 152.0f, 520.0f, 4.6f, 1080.0f, 5.8f, 2380.0f, 6.0f},
    {210u, 1.00f, 0.01f, 2500.0f, 152.0f, 128.0f, 560.0f, 5.5f, 890.0f,  6.6f, 1740.0f, 6.5f},
    {125u, 0.62f, 0.00f, 2200.0f, 128.0f, 112.0f, 300.0f, 5.0f, 1080.0f, 6.0f, 2340.0f, 6.2f},
    {90u,  0.00f, 0.00f, 2200.0f, 112.0f, 112.0f, 300.0f, 4.5f, 1080.0f, 5.5f, 2340.0f, 6.0f},
};

// "POCK-ET!" (Civic)
constexpr PhonemeSeg kScriptCivicPocket[] = {
    {32u,  0.00f, 0.30f, 2200.0f, 146.0f, 150.0f, 560.0f, 4.6f, 1060.0f, 5.8f, 2440.0f, 6.0f},
    {125u, 0.96f, 0.01f, 2700.0f, 150.0f, 160.0f, 695.0f, 5.4f, 1090.0f, 6.5f, 2460.0f, 6.4f},
    {28u,  0.00f, 0.28f, 2750.0f, 150.0f, 146.0f, 480.0f, 4.6f, 1780.0f, 5.8f, 2500.0f, 6.0f},
    {105u, 0.90f, 0.01f, 2800.0f, 146.0f, 124.0f, 495.0f, 5.3f, 1840.0f, 6.4f, 2520.0f, 6.4f},
    {34u,  0.00f, 0.32f, 3600.0f, 122.0f, 118.0f, 420.0f, 4.6f, 1820.0f, 5.6f, 2560.0f, 6.0f},
    {80u,  0.00f, 0.00f, 2600.0f, 118.0f, 118.0f, 420.0f, 4.5f, 1720.0f, 5.5f, 2500.0f, 6.0f},
};

// "ROCK-ET!" (Civic)
constexpr PhonemeSeg kScriptCivicRocket[] = {
    {52u,  0.74f, 0.02f, 2500.0f, 146.0f, 154.0f, 440.0f, 5.0f, 1320.0f, 6.0f, 1820.0f, 6.2f},
    {135u, 0.98f, 0.01f, 2600.0f, 154.0f, 162.0f, 690.0f, 5.4f, 1080.0f, 6.5f, 2440.0f, 6.5f},
    {28u,  0.00f, 0.28f, 2650.0f, 148.0f, 146.0f, 430.0f, 4.6f, 1800.0f, 5.8f, 2500.0f, 6.0f},
    {100u, 0.90f, 0.01f, 2800.0f, 146.0f, 128.0f, 415.0f, 5.2f, 1940.0f, 6.4f, 2560.0f, 6.4f},
    {36u,  0.00f, 0.32f, 3600.0f, 126.0f, 120.0f, 420.0f, 4.6f, 1820.0f, 5.6f, 2560.0f, 6.0f},
    {80u,  0.00f, 0.00f, 2600.0f, 120.0f, 120.0f, 420.0f, 4.5f, 1700.0f, 5.5f, 2500.0f, 6.0f},
};

// "TIM-BER!" (Civic)
constexpr PhonemeSeg kScriptCivicTimber[] = {
    {32u,  0.00f, 0.34f, 3500.0f, 152.0f, 158.0f, 380.0f, 4.6f, 1780.0f, 5.8f, 2520.0f, 6.0f},
    {130u, 0.98f, 0.01f, 2800.0f, 158.0f, 166.0f, 395.0f, 5.4f, 2060.0f, 6.6f, 2620.0f, 6.6f},
    {52u,  0.66f, 0.00f, 2100.0f, 158.0f, 148.0f, 300.0f, 4.9f, 1180.0f, 5.8f, 2360.0f, 6.0f},
    {32u,  0.48f, 0.16f, 1950.0f, 146.0f, 142.0f, 460.0f, 4.8f, 1300.0f, 5.8f, 1820.0f, 6.0f},
    {195u, 0.96f, 0.01f, 2400.0f, 142.0f, 108.0f, 480.0f, 5.4f, 1340.0f, 6.4f, 1720.0f, 6.5f},
    {85u,  0.00f, 0.00f, 2200.0f, 108.0f, 108.0f, 460.0f, 4.5f, 1300.0f, 5.5f, 1760.0f, 6.0f},
};

// "TOW-ER BLITZ!" (Civic Ultimate)
constexpr PhonemeSeg kScriptCivicUltimate[] = {
    {32u,  0.00f, 0.34f, 3500.0f, 146.0f, 152.0f, 540.0f, 4.6f, 1380.0f, 5.8f, 2480.0f, 6.0f},
    {135u, 0.98f, 0.01f, 2700.0f, 152.0f, 166.0f, 725.0f, 5.4f, 1120.0f, 6.5f, 2460.0f, 6.5f},
    {78u,  0.88f, 0.01f, 2600.0f, 166.0f, 154.0f, 360.0f, 5.3f, 880.0f,  6.4f, 2320.0f, 6.4f},
    {95u,  0.86f, 0.01f, 2400.0f, 152.0f, 144.0f, 475.0f, 5.2f, 1340.0f, 6.2f, 1740.0f, 6.3f},
    {36u,  0.00f, 0.00f, 2400.0f, 146.0f, 146.0f, 440.0f, 4.5f, 1400.0f, 5.5f, 2300.0f, 6.0f},
    {34u,  0.56f, 0.22f, 2100.0f, 148.0f, 156.0f, 360.0f, 4.8f, 1780.0f, 6.0f, 2500.0f, 6.2f},
    {155u, 1.00f, 0.02f, 2900.0f, 156.0f, 168.0f, 410.0f, 5.4f, 2060.0f, 6.6f, 2680.0f, 6.6f},
    {76u,  0.00f, 0.34f, 4350.0f, 140.0f, 132.0f, 420.0f, 4.6f, 1860.0f, 5.6f, 2680.0f, 6.2f},
    {85u,  0.00f, 0.00f, 3000.0f, 132.0f, 132.0f, 420.0f, 4.5f, 1780.0f, 5.5f, 2600.0f, 6.0f},
};

// "PHASE SHIFT!" (Fluxo stance morph)
constexpr PhonemeSeg kScriptFluxoShift[] = {
    {42u,  0.00f, 0.34f, 3300.0f, 146.0f, 150.0f, 480.0f, 4.6f, 1500.0f, 5.8f, 2500.0f, 6.0f},
    {125u, 0.96f, 0.02f, 2900.0f, 150.0f, 166.0f, 510.0f, 5.4f, 1940.0f, 6.6f, 2560.0f, 6.6f},
    {75u,  0.86f, 0.02f, 2900.0f, 166.0f, 154.0f, 390.0f, 5.4f, 2120.0f, 6.6f, 2640.0f, 6.6f},
    {52u,  0.00f, 0.36f, 4200.0f, 152.0f, 148.0f, 420.0f, 4.6f, 1860.0f, 5.6f, 2640.0f, 6.0f},
    {56u,  0.00f, 0.34f, 3900.0f, 148.0f, 146.0f, 390.0f, 4.6f, 1780.0f, 5.6f, 2580.0f, 6.0f},
    {125u, 0.96f, 0.01f, 2800.0f, 146.0f, 134.0f, 395.0f, 5.4f, 2060.0f, 6.6f, 2620.0f, 6.6f},
    {48u,  0.00f, 0.30f, 3400.0f, 132.0f, 126.0f, 420.0f, 4.6f, 1800.0f, 5.6f, 2560.0f, 6.0f},
    {80u,  0.00f, 0.00f, 2600.0f, 126.0f, 126.0f, 420.0f, 4.5f, 1720.0f, 5.5f, 2500.0f, 6.0f},
};

// "HY-DRO!" (Fluxo Hydro)
constexpr PhonemeSeg kScriptFluxoHydro[] = {
    {40u,  0.00f, 0.28f, 2600.0f, 148.0f, 154.0f, 660.0f, 4.6f, 1200.0f, 5.8f, 2480.0f, 6.0f},
    {145u, 0.98f, 0.01f, 2800.0f, 154.0f, 170.0f, 720.0f, 5.4f, 1140.0f, 6.5f, 2480.0f, 6.5f},
    {80u,  0.86f, 0.01f, 2800.0f, 170.0f, 154.0f, 395.0f, 5.4f, 2040.0f, 6.6f, 2620.0f, 6.6f},
    {38u,  0.56f, 0.20f, 2400.0f, 150.0f, 146.0f, 450.0f, 4.8f, 1300.0f, 5.8f, 1860.0f, 6.0f},
    {165u, 0.98f, 0.01f, 2400.0f, 146.0f, 118.0f, 500.0f, 5.4f, 890.0f,  6.5f, 2360.0f, 6.5f},
    {85u,  0.00f, 0.00f, 2400.0f, 118.0f, 118.0f, 460.0f, 4.5f, 880.0f,  5.5f, 2300.0f, 6.0f},
};

// "BI-O WHIP!" (Fluxo Bio)
constexpr PhonemeSeg kScriptFluxoBio[] = {
    {32u,  0.52f, 0.20f, 2000.0f, 142.0f, 148.0f, 600.0f, 4.6f, 1180.0f, 5.8f, 2440.0f, 6.0f},
    {135u, 0.96f, 0.01f, 2800.0f, 148.0f, 162.0f, 725.0f, 5.4f, 1130.0f, 6.5f, 2460.0f, 6.5f},
    {125u, 0.92f, 0.01f, 2500.0f, 162.0f, 148.0f, 505.0f, 5.3f, 890.0f,  6.4f, 2340.0f, 6.4f},
    {36u,  0.00f, 0.00f, 2400.0f, 146.0f, 146.0f, 420.0f, 4.5f, 1300.0f, 5.5f, 2360.0f, 6.0f},
    {44u,  0.64f, 0.16f, 2300.0f, 148.0f, 156.0f, 325.0f, 5.0f, 780.0f,  6.0f, 2300.0f, 6.2f},
    {130u, 0.96f, 0.01f, 2800.0f, 156.0f, 128.0f, 395.0f, 5.4f, 2040.0f, 6.6f, 2600.0f, 6.6f},
    {34u,  0.00f, 0.30f, 2400.0f, 124.0f, 120.0f, 440.0f, 4.6f, 1600.0f, 5.6f, 2440.0f, 6.0f},
    {80u,  0.00f, 0.00f, 2400.0f, 120.0f, 120.0f, 420.0f, 4.5f, 1500.0f, 5.5f, 2400.0f, 6.0f},
};

// "FLARE BLITZ!" (Fluxo Pyro)
constexpr PhonemeSeg kScriptFluxoPyro[] = {
    {40u,  0.00f, 0.32f, 3200.0f, 138.0f, 142.0f, 480.0f, 4.6f, 1400.0f, 5.8f, 2440.0f, 6.0f},
    {145u, 0.98f, 0.01f, 2700.0f, 142.0f, 156.0f, 560.0f, 5.4f, 1840.0f, 6.5f, 2480.0f, 6.4f},
    {62u,  0.80f, 0.01f, 2400.0f, 156.0f, 146.0f, 460.0f, 5.1f, 1320.0f, 6.1f, 1780.0f, 6.2f},
    {32u,  0.00f, 0.00f, 2400.0f, 144.0f, 144.0f, 420.0f, 4.5f, 1400.0f, 5.5f, 2320.0f, 6.0f},
    {34u,  0.56f, 0.22f, 2100.0f, 146.0f, 154.0f, 360.0f, 4.8f, 1780.0f, 6.0f, 2500.0f, 6.2f},
    {155u, 1.00f, 0.02f, 2900.0f, 154.0f, 166.0f, 410.0f, 5.4f, 2060.0f, 6.6f, 2680.0f, 6.6f},
    {74u,  0.00f, 0.34f, 4300.0f, 138.0f, 128.0f, 420.0f, 4.6f, 1860.0f, 5.6f, 2680.0f, 6.2f},
    {85u,  0.00f, 0.00f, 3000.0f, 128.0f, 128.0f, 420.0f, 4.5f, 1780.0f, 5.5f, 2600.0f, 6.0f},
};

// "TRI-CORE!" (Fluxo Ultimate — Tri-Core Convergence)
constexpr PhonemeSeg kScriptFluxoUltimate[] = {
    {32u,  0.00f, 0.34f, 3500.0f, 146.0f, 152.0f, 420.0f, 4.6f, 1520.0f, 5.8f, 2480.0f, 6.0f},
    {52u,  0.76f, 0.02f, 2500.0f, 152.0f, 158.0f, 450.0f, 5.1f, 1320.0f, 6.1f, 1820.0f, 6.2f},
    {150u, 0.98f, 0.01f, 2800.0f, 158.0f, 172.0f, 730.0f, 5.4f, 1140.0f, 6.5f, 2480.0f, 6.5f},
    {85u,  0.88f, 0.01f, 2800.0f, 172.0f, 156.0f, 395.0f, 5.5f, 2060.0f, 6.6f, 2620.0f, 6.6f},
    {34u,  0.00f, 0.32f, 2600.0f, 154.0f, 150.0f, 460.0f, 4.8f, 1480.0f, 5.8f, 2440.0f, 6.0f},
    {215u, 1.00f, 0.01f, 2400.0f, 152.0f, 116.0f, 510.0f, 5.5f, 890.0f,  6.6f, 2360.0f, 6.6f},
    {75u,  0.74f, 0.01f, 2300.0f, 116.0f, 108.0f, 470.0f, 5.1f, 1320.0f, 6.1f, 1760.0f, 6.2f},
    {95u,  0.00f, 0.00f, 2400.0f, 108.0f, 108.0f, 440.0f, 4.5f, 1280.0f, 5.5f, 1800.0f, 6.0f},
};

struct VoiceProfile {
    float pitch_scale;
    float formant_scale;
    float detune_ratio;
    float fifth_mix;
    float oct_mix;
    float glottal_alpha;
    float vibrato_hz;
    float vibrato_depth;
    float comb_fb;
    std::size_t comb_tap;
    float drive;
    float output_gain;
    float duck_target;
    float post_lp_alpha;
};

constexpr VoiceProfile kAnnouncerProfile = {
    1.00f, 1.00f, 1.0035f, 0.15f, 0.09f, 0.115f, 5.4f, 0.0085f,
    0.12f, 240u, 0.92f, 0.72f, 0.48f, 0.46f,
};

[[nodiscard]] VoiceProfile get_callout_profile(FighterCalloutCue cue) noexcept {
    switch (cue) {
        case FighterCalloutCue::VanguardAegis:
        case FighterCalloutCue::VanguardUltimate:
            return {1.08f, 1.02f, 1.0035f, 0.10f, 0.06f, 0.125f, 5.8f, 0.008f,
                    0.08f, 216u, 0.94f, 0.64f, 0.22f, 0.48f};
        case FighterCalloutCue::StrikerPowerPunch:
        case FighterCalloutCue::StrikerUltimate:
            return {1.32f, 1.06f, 1.0040f, 0.06f, 0.04f, 0.150f, 6.2f, 0.008f,
                    0.06f, 180u, 1.05f, 0.62f, 0.22f, 0.52f};
        case FighterCalloutCue::BlitzRush:
        case FighterCalloutCue::BlitzUltimate:
            return {1.44f, 1.12f, 1.0070f, 0.16f, 0.12f, 0.160f, 4.6f, 0.006f,
                    0.22f, 144u, 0.98f, 0.58f, 0.20f, 0.56f};
        case FighterCalloutCue::ZephyrDrop:
        case FighterCalloutCue::ZephyrUltimate:
            return {1.62f, 1.18f, 1.0050f, 0.12f, 0.14f, 0.140f, 6.8f, 0.016f,
                    0.07f, 264u, 0.85f, 0.60f, 0.20f, 0.54f};
        case FighterCalloutCue::TitanMegaton:
        case FighterCalloutCue::TitanUltimate:
            return {0.66f, 0.84f, 1.0045f, 0.14f, 0.03f, 0.092f, 4.2f, 0.006f,
                    0.14f, 320u, 1.06f, 0.70f, 0.25f, 0.40f};
        case FighterCalloutCue::QuakeAnchor:
        case FighterCalloutCue::QuakeUltimate:
            return {0.78f, 0.90f, 1.0050f, 0.16f, 0.05f, 0.100f, 4.5f, 0.006f,
                    0.16f, 288u, 1.02f, 0.66f, 0.24f, 0.42f};
        case FighterCalloutCue::EsperPsiFlash:
        case FighterCalloutCue::EsperPsiBurn:
        case FighterCalloutCue::EsperPsiRocket:
        case FighterCalloutCue::EsperUltimate:
            return {1.92f, 1.24f, 1.0060f, 0.18f, 0.14f, 0.170f, 6.5f, 0.014f,
                    0.15f, 192u, 0.86f, 0.56f, 0.22f, 0.58f};
        case FighterCalloutCue::CivicPocket:
        case FighterCalloutCue::CivicRocket:
        case FighterCalloutCue::CivicTimber:
        case FighterCalloutCue::CivicUltimate:
            return {1.48f, 1.14f, 1.0055f, 0.11f, 0.08f, 0.152f, 6.4f, 0.012f,
                    0.14f, 168u, 0.96f, 0.60f, 0.22f, 0.54f};
        case FighterCalloutCue::FluxoShift:
        case FighterCalloutCue::FluxoUltimate:
            return {1.24f, 1.10f, 1.0062f, 0.18f, 0.14f, 0.148f, 5.8f, 0.011f,
                    0.19f, 172u, 0.98f, 0.64f, 0.23f, 0.55f};
        case FighterCalloutCue::FluxoHydro:
            return {1.40f, 1.16f, 1.0058f, 0.14f, 0.10f, 0.158f, 6.2f, 0.010f,
                    0.20f, 152u, 0.92f, 0.60f, 0.21f, 0.58f};
        case FighterCalloutCue::FluxoBio:
            return {1.18f, 1.08f, 1.0050f, 0.16f, 0.09f, 0.142f, 5.6f, 0.012f,
                    0.16f, 196u, 0.94f, 0.62f, 0.22f, 0.52f};
        case FighterCalloutCue::FluxoPyro:
            return {0.88f, 0.94f, 1.0055f, 0.15f, 0.06f, 0.112f, 4.8f, 0.008f,
                    0.15f, 260u, 1.08f, 0.66f, 0.24f, 0.44f};
        case FighterCalloutCue::None:
        default:
            return kAnnouncerProfile;
    }
}

[[nodiscard]] bool is_ultimate_callout(FighterCalloutCue cue) noexcept {
    switch (cue) {
        case FighterCalloutCue::VanguardUltimate:
        case FighterCalloutCue::StrikerUltimate:
        case FighterCalloutCue::BlitzUltimate:
        case FighterCalloutCue::ZephyrUltimate:
        case FighterCalloutCue::TitanUltimate:
        case FighterCalloutCue::QuakeUltimate:
        case FighterCalloutCue::EsperUltimate:
        case FighterCalloutCue::CivicUltimate:
        case FighterCalloutCue::FluxoUltimate:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] bool is_countdown_cue(AnnouncerCue cue) noexcept {
    return cue == AnnouncerCue::Three || cue == AnnouncerCue::Two || cue == AnnouncerCue::One;
}

void get_script(AnnouncerCue cue, const PhonemeSeg*& out_ptr, std::size_t& out_len) noexcept {
    switch (cue) {
        case AnnouncerCue::Fight:
            out_ptr = kScriptFight;
            out_len = sizeof(kScriptFight) / sizeof(kScriptFight[0]);
            return;
        case AnnouncerCue::KO:
            out_ptr = kScriptKO;
            out_len = sizeof(kScriptKO) / sizeof(kScriptKO[0]);
            return;
        case AnnouncerCue::FinalTwo:
            out_ptr = kScriptFinalTwo;
            out_len = sizeof(kScriptFinalTwo) / sizeof(kScriptFinalTwo[0]);
            return;
        case AnnouncerCue::LastStock:
            out_ptr = kScriptLastLife;
            out_len = sizeof(kScriptLastLife) / sizeof(kScriptLastLife[0]);
            return;
        case AnnouncerCue::Three:
            out_ptr = kScriptThree;
            out_len = sizeof(kScriptThree) / sizeof(kScriptThree[0]);
            return;
        case AnnouncerCue::Two:
            out_ptr = kScriptTwo;
            out_len = sizeof(kScriptTwo) / sizeof(kScriptTwo[0]);
            return;
        case AnnouncerCue::One:
            out_ptr = kScriptOne;
            out_len = sizeof(kScriptOne) / sizeof(kScriptOne[0]);
            return;
        case AnnouncerCue::Game:
        default:
            out_ptr = kScriptGame;
            out_len = sizeof(kScriptGame) / sizeof(kScriptGame[0]);
            return;
    }
}

void get_callout_script(FighterCalloutCue cue, const PhonemeSeg*& out_ptr, std::size_t& out_len) noexcept {
    switch (cue) {
        case FighterCalloutCue::VanguardAegis:
            out_ptr = kScriptVanguardAegis;
            out_len = sizeof(kScriptVanguardAegis) / sizeof(kScriptVanguardAegis[0]);
            return;
        case FighterCalloutCue::VanguardUltimate:
            out_ptr = kScriptVanguardUltimate;
            out_len = sizeof(kScriptVanguardUltimate) / sizeof(kScriptVanguardUltimate[0]);
            return;
        case FighterCalloutCue::StrikerPowerPunch:
            out_ptr = kScriptStrikerPowerPunch;
            out_len = sizeof(kScriptStrikerPowerPunch) / sizeof(kScriptStrikerPowerPunch[0]);
            return;
        case FighterCalloutCue::StrikerUltimate:
            out_ptr = kScriptStrikerUltimate;
            out_len = sizeof(kScriptStrikerUltimate) / sizeof(kScriptStrikerUltimate[0]);
            return;
        case FighterCalloutCue::BlitzRush:
            out_ptr = kScriptBlitzRush;
            out_len = sizeof(kScriptBlitzRush) / sizeof(kScriptBlitzRush[0]);
            return;
        case FighterCalloutCue::BlitzUltimate:
            out_ptr = kScriptBlitzUltimate;
            out_len = sizeof(kScriptBlitzUltimate) / sizeof(kScriptBlitzUltimate[0]);
            return;
        case FighterCalloutCue::ZephyrDrop:
            out_ptr = kScriptZephyrDrop;
            out_len = sizeof(kScriptZephyrDrop) / sizeof(kScriptZephyrDrop[0]);
            return;
        case FighterCalloutCue::ZephyrUltimate:
            out_ptr = kScriptZephyrUltimate;
            out_len = sizeof(kScriptZephyrUltimate) / sizeof(kScriptZephyrUltimate[0]);
            return;
        case FighterCalloutCue::TitanMegaton:
            out_ptr = kScriptTitanMegaton;
            out_len = sizeof(kScriptTitanMegaton) / sizeof(kScriptTitanMegaton[0]);
            return;
        case FighterCalloutCue::TitanUltimate:
            out_ptr = kScriptTitanUltimate;
            out_len = sizeof(kScriptTitanUltimate) / sizeof(kScriptTitanUltimate[0]);
            return;
        case FighterCalloutCue::QuakeAnchor:
            out_ptr = kScriptQuakeAnchor;
            out_len = sizeof(kScriptQuakeAnchor) / sizeof(kScriptQuakeAnchor[0]);
            return;
        case FighterCalloutCue::QuakeUltimate:
            out_ptr = kScriptQuakeUltimate;
            out_len = sizeof(kScriptQuakeUltimate) / sizeof(kScriptQuakeUltimate[0]);
            return;
        case FighterCalloutCue::EsperPsiFlash:
            out_ptr = kScriptEsperPsiFlash;
            out_len = sizeof(kScriptEsperPsiFlash) / sizeof(kScriptEsperPsiFlash[0]);
            return;
        case FighterCalloutCue::EsperPsiBurn:
            out_ptr = kScriptEsperPsiBurn;
            out_len = sizeof(kScriptEsperPsiBurn) / sizeof(kScriptEsperPsiBurn[0]);
            return;
        case FighterCalloutCue::EsperPsiRocket:
            out_ptr = kScriptEsperPsiRocket;
            out_len = sizeof(kScriptEsperPsiRocket) / sizeof(kScriptEsperPsiRocket[0]);
            return;
        case FighterCalloutCue::EsperUltimate:
            out_ptr = kScriptEsperUltimate;
            out_len = sizeof(kScriptEsperUltimate) / sizeof(kScriptEsperUltimate[0]);
            return;
        case FighterCalloutCue::CivicPocket:
            out_ptr = kScriptCivicPocket;
            out_len = sizeof(kScriptCivicPocket) / sizeof(kScriptCivicPocket[0]);
            return;
        case FighterCalloutCue::CivicRocket:
            out_ptr = kScriptCivicRocket;
            out_len = sizeof(kScriptCivicRocket) / sizeof(kScriptCivicRocket[0]);
            return;
        case FighterCalloutCue::CivicTimber:
            out_ptr = kScriptCivicTimber;
            out_len = sizeof(kScriptCivicTimber) / sizeof(kScriptCivicTimber[0]);
            return;
        case FighterCalloutCue::CivicUltimate:
            out_ptr = kScriptCivicUltimate;
            out_len = sizeof(kScriptCivicUltimate) / sizeof(kScriptCivicUltimate[0]);
            return;
        case FighterCalloutCue::FluxoShift:
            out_ptr = kScriptFluxoShift;
            out_len = sizeof(kScriptFluxoShift) / sizeof(kScriptFluxoShift[0]);
            return;
        case FighterCalloutCue::FluxoHydro:
            out_ptr = kScriptFluxoHydro;
            out_len = sizeof(kScriptFluxoHydro) / sizeof(kScriptFluxoHydro[0]);
            return;
        case FighterCalloutCue::FluxoBio:
            out_ptr = kScriptFluxoBio;
            out_len = sizeof(kScriptFluxoBio) / sizeof(kScriptFluxoBio[0]);
            return;
        case FighterCalloutCue::FluxoPyro:
            out_ptr = kScriptFluxoPyro;
            out_len = sizeof(kScriptFluxoPyro) / sizeof(kScriptFluxoPyro[0]);
            return;
        case FighterCalloutCue::FluxoUltimate:
            out_ptr = kScriptFluxoUltimate;
            out_len = sizeof(kScriptFluxoUltimate) / sizeof(kScriptFluxoUltimate[0]);
            return;
        case FighterCalloutCue::None:
        default:
            out_ptr = nullptr;
            out_len = 0u;
            return;
    }
}

[[nodiscard]] float next_rng_noise(uint32_t& s) noexcept {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    if (s == 0u) {
        s = 0xC0DEC45Eu;
    }
    return (static_cast<float>(s & 0xFFFFu) / 32767.5f) - 1.0f;
}

[[nodiscard]] float poly_blep(float t, float dt) noexcept {
    if (dt <= 0.0f) {
        return 0.0f;
    }
    if (t < dt) {
        const float x = t / dt;
        return x + x - x * x - 1.0f;
    }
    if (t > 1.0f - dt) {
        const float x = (t - 1.0f) / dt;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}

// Unity-gain normalized TPT SVF bandpass (k * v1 peaks cleanly at 0 dB for any Q).
[[nodiscard]] float step_svf_bp_unity(
    float input,
    float cutoff_hz,
    float q,
    float& ic1,
    float& ic2) noexcept {
    const float fc = std::clamp(cutoff_hz, 80.0f, 12000.0f);
    const float g = std::tan(kPi * fc * kInvSr);
    const float k = 1.0f / std::clamp(q, 0.8f, 10.0f);
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;

    const float v3 = input - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    if (!std::isfinite(ic1) || std::fabs(ic1) < 1e-24f) {
        ic1 = 0.0f;
    }
    if (!std::isfinite(ic2) || std::fabs(ic2) < 1e-24f) {
        ic2 = 0.0f;
    }
    return k * v1;
}

}  // namespace

const char* announcer_cue_label(AnnouncerCue cue) noexcept {
    switch (cue) {
        case AnnouncerCue::Fight:
            return "FIGHT!";
        case AnnouncerCue::KO:
            return "K.O.!";
        case AnnouncerCue::FinalTwo:
            return "FINAL TWO!";
        case AnnouncerCue::LastStock:
            return "LAST LIFE!";
        case AnnouncerCue::Three:
            return "THREE!";
        case AnnouncerCue::Two:
            return "TWO!";
        case AnnouncerCue::One:
            return "ONE!";
        case AnnouncerCue::Game:
        default:
            return "GAME!";
    }
}

const char* fighter_callout_label(FighterCalloutCue cue) noexcept {
    switch (cue) {
        case FighterCalloutCue::VanguardAegis:
            return "AE-GIS!";
        case FighterCalloutCue::VanguardUltimate:
            return "HY-PER-BEAM!";
        case FighterCalloutCue::StrikerPowerPunch:
            return "PO-WER PUNCH!";
        case FighterCalloutCue::StrikerUltimate:
            return "O-VER-DRIVE!";
        case FighterCalloutCue::BlitzRush:
            return "BLITZ!";
        case FighterCalloutCue::BlitzUltimate:
            return "OR-BI-TAL!";
        case FighterCalloutCue::ZephyrDrop:
            return "DROP!";
        case FighterCalloutCue::ZephyrUltimate:
            return "SU-PER-NO-VA!";
        case FighterCalloutCue::TitanMegaton:
            return "ME-GA-TON!";
        case FighterCalloutCue::TitanUltimate:
            return "CO-LOS-SUS!";
        case FighterCalloutCue::QuakeAnchor:
            return "QUAKE!";
        case FighterCalloutCue::QuakeUltimate:
            return "TEC-TO-NIC!";
        case FighterCalloutCue::EsperPsiFlash:
            return "PSI-FLASH!";
        case FighterCalloutCue::EsperPsiBurn:
            return "PSI-BURN!";
        case FighterCalloutCue::EsperPsiRocket:
            return "PSI-ROCK-ET!";
        case FighterCalloutCue::EsperUltimate:
            return "AS-TRAL STORM!";
        case FighterCalloutCue::CivicPocket:
            return "POCK-ET!";
        case FighterCalloutCue::CivicRocket:
            return "ROCK-ET!";
        case FighterCalloutCue::CivicTimber:
            return "TIM-BER!";
        case FighterCalloutCue::CivicUltimate:
            return "TOW-ER BLITZ!";
        case FighterCalloutCue::FluxoShift:
            return "PHASE SHIFT!";
        case FighterCalloutCue::FluxoHydro:
            return "HY-DRO!";
        case FighterCalloutCue::FluxoBio:
            return "BI-O WHIP!";
        case FighterCalloutCue::FluxoPyro:
            return "FLARE BLITZ!";
        case FighterCalloutCue::FluxoUltimate:
            return "TRI-CORE!";
        case FighterCalloutCue::None:
        default:
            return "";
    }
}

uint8_t VoiceSynth::cue_priority(AnnouncerCue cue) noexcept {
    switch (cue) {
        case AnnouncerCue::Game:
            return 4u;
        case AnnouncerCue::KO:
        case AnnouncerCue::Fight:
            return 3u;
        case AnnouncerCue::LastStock:
        case AnnouncerCue::Three:
        case AnnouncerCue::Two:
        case AnnouncerCue::One:
            return 2u;
        case AnnouncerCue::FinalTwo:
        default:
            return 1u;
    }
}

uint8_t VoiceSynth::callout_priority(FighterCalloutCue cue) noexcept {
    if (cue == FighterCalloutCue::None) {
        return 0u;
    }
    return is_ultimate_callout(cue) ? 3u : 2u;
}

void VoiceSynth::clear() noexcept {
    active_ = false;
    is_callout_ = false;
    active_callout_ = FighterCalloutCue::None;
    has_pending_ = false;
    seg_index_ = 0u;
    seg_sample_ = 0u;
    total_samples_ = 0u;
    glottal_lp_ = 0.0f;
    post_lp_ = 0.0f;
    cur_voiced_ = 0.0f;
    cur_noise_ = 0.0f;
    stinger_env_ = 0.0f;
    f1_svf_ = {};
    f2_svf_ = {};
    f3_svf_ = {};
    noise_svf_ = {};
    delay_l_.fill(0.0f);
    delay_r_.fill(0.0f);
    delay_write_ = 0u;
    duck_env_ = 0.0f;
}

void VoiceSynth::start_cue(AnnouncerCue cue) noexcept {
    active_ = true;
    is_callout_ = false;
    active_cue_ = cue;
    active_callout_ = FighterCalloutCue::None;
    seg_index_ = 0u;
    seg_sample_ = 0u;
    total_samples_ = 0u;
    cur_voiced_ = 0.0f;
    cur_noise_ = 0.0f;
    glottal_lp_ = 0.0f;
    post_lp_ = 0.0f;
    f1_svf_ = {};
    f2_svf_ = {};
    f3_svf_ = {};
    noise_svf_ = {};
    stinger_phase_1_ = 0.0f;
    stinger_phase_2_ = 0.0f;
    stinger_env_ = (cue == AnnouncerCue::Fight || cue == AnnouncerCue::Game) ? 1.0f : 0.0f;

    const PhonemeSeg* script = nullptr;
    std::size_t len = 0u;
    get_script(cue, script, len);
    if (len > 0u) {
        cur_f0_ = script[0].f0_start;
        cur_f1_ = script[0].f1_hz;
        cur_f2_ = script[0].f2_hz;
        cur_f3_ = script[0].f3_hz;
        cur_q1_ = script[0].f1_q;
        cur_q2_ = script[0].f2_q;
        cur_q3_ = script[0].f3_q;
        cur_noise_hz_ = script[0].noise_hz;
    }
}

void VoiceSynth::start_callout(FighterCalloutCue cue) noexcept {
    const PhonemeSeg* script = nullptr;
    std::size_t len = 0u;
    get_callout_script(cue, script, len);
    if (script == nullptr || len == 0u) {
        return;
    }

    const VoiceProfile profile = get_callout_profile(cue);
    active_ = true;
    is_callout_ = true;
    active_callout_ = cue;
    has_pending_ = false;
    seg_index_ = 0u;
    seg_sample_ = 0u;
    total_samples_ = 0u;
    cur_voiced_ = 0.0f;
    cur_noise_ = 0.0f;
    glottal_lp_ = 0.0f;
    post_lp_ = 0.0f;
    f1_svf_ = {};
    f2_svf_ = {};
    f3_svf_ = {};
    noise_svf_ = {};
    stinger_phase_1_ = 0.0f;
    stinger_phase_2_ = 0.0f;
    stinger_env_ = is_ultimate_callout(cue) ? 0.65f : 0.0f;

    cur_f0_ = script[0].f0_start * profile.pitch_scale;
    cur_f1_ = script[0].f1_hz * profile.formant_scale;
    cur_f2_ = script[0].f2_hz * profile.formant_scale;
    cur_f3_ = script[0].f3_hz * profile.formant_scale;
    cur_q1_ = script[0].f1_q;
    cur_q2_ = script[0].f2_q;
    cur_q3_ = script[0].f3_q;
    cur_noise_hz_ = script[0].noise_hz;
}

void VoiceSynth::trigger(AnnouncerCue cue) noexcept {
    if (!active_ || is_callout_) {
        has_pending_ = false;
        start_cue(cue);
        return;
    }
    if (active_cue_ == cue) {
        return;
    }
    const uint8_t new_p = cue_priority(cue);
    const uint8_t cur_p = cue_priority(active_cue_);
    if (new_p > cur_p || cue == AnnouncerCue::Game || cue == AnnouncerCue::Fight ||
        (is_countdown_cue(cue) && is_countdown_cue(active_cue_))) {
        has_pending_ = false;
        start_cue(cue);
        return;
    }
    if (!has_pending_ || new_p >= cue_priority(pending_cue_)) {
        if (pending_cue_ != cue || !has_pending_) {
            has_pending_ = true;
            pending_cue_ = cue;
        }
    }
}

void VoiceSynth::trigger_callout(FighterCalloutCue cue) noexcept {
    if (cue == FighterCalloutCue::None) {
        return;
    }
    if (active_ && is_callout_ && active_callout_ == cue) {
        return;
    }
    if (!active_ || !is_callout_ || callout_priority(cue) >= callout_priority(active_callout_)) {
        start_callout(cue);
    }
}

void VoiceSynth::render_frame(float& out_l, float& out_r) noexcept {
    constexpr float kDuckAttack = 1.0f / (0.015f * static_cast<float>(kSampleRate));
    constexpr float kDuckRelease = 1.0f / (0.240f * static_cast<float>(kSampleRate));
    constexpr float kParamSmooth = 1.0f / (0.010f * static_cast<float>(kSampleRate));
    constexpr float kEnvSmooth = 1.0f / (0.014f * static_cast<float>(kSampleRate));

    if (!active_) {
        if (has_pending_) {
            has_pending_ = false;
            start_cue(pending_cue_);
        }
    }

    const VoiceProfile profile = is_callout_ ? get_callout_profile(active_callout_) : kAnnouncerProfile;
    float dry = 0.0f;
    float stinger_l = 0.0f;
    float stinger_r = 0.0f;

    if (active_) {
        const PhonemeSeg* script = nullptr;
        std::size_t script_len = 0u;
        if (is_callout_) {
            get_callout_script(active_callout_, script, script_len);
        } else {
            get_script(active_cue_, script, script_len);
        }

        if (script == nullptr || seg_index_ >= script_len) {
            active_ = false;
        } else {
            const PhonemeSeg& seg = script[seg_index_];
            const uint32_t seg_dur = std::max<uint32_t>(
                1u, static_cast<uint32_t>((static_cast<uint64_t>(seg.duration_ms) * kSampleRate) / 1000u));
            const float seg_t = static_cast<float>(seg_sample_) / static_cast<float>(seg_dur);
            const float target_f0 =
                (seg.f0_start + (seg.f0_end - seg.f0_start) * seg_t) * profile.pitch_scale;

            cur_f0_ += (target_f0 - cur_f0_) * kParamSmooth;
            cur_f1_ += (seg.f1_hz * profile.formant_scale - cur_f1_) * kParamSmooth;
            cur_f2_ += (seg.f2_hz * profile.formant_scale - cur_f2_) * kParamSmooth;
            cur_f3_ += (seg.f3_hz * profile.formant_scale - cur_f3_) * kParamSmooth;
            cur_q1_ += (seg.f1_q - cur_q1_) * kParamSmooth;
            cur_q2_ += (seg.f2_q - cur_q2_) * kParamSmooth;
            cur_q3_ += (seg.f3_q - cur_q3_) * kParamSmooth;
            cur_voiced_ += (seg.voiced_gain - cur_voiced_) * kEnvSmooth;
            cur_noise_ += (seg.noise_gain - cur_noise_) * (kEnvSmooth * 1.4f);
            cur_noise_hz_ += (seg.noise_hz - cur_noise_hz_) * kParamSmooth;

            // Expressive cyber-vocoder carrier with per-fighter vocal vibrato & formant tract profile
            vibrato_phase_ += profile.vibrato_hz * kInvSr;
            if (vibrato_phase_ >= 1.0f) {
                vibrato_phase_ -= 1.0f;
            }
            const float vib_depth = (seg.duration_ms >= 150u && seg_t > 0.25f) ? profile.vibrato_depth : 0.002f;
            const float f0_expr = cur_f0_ * (1.0f + vib_depth * std::sin(vibrato_phase_ * kTwoPi));

            const float dt_a = std::clamp(f0_expr * kInvSr, 0.0005f, 0.15f);
            const float dt_b = std::clamp((f0_expr * profile.detune_ratio) * kInvSr, 0.0005f, 0.15f);
            const float dt_5 = std::clamp((f0_expr * 1.4983f) * kInvSr, 0.0005f, 0.22f);
            const float dt_8 = std::clamp((f0_expr * 2.0000f) * kInvSr, 0.0005f, 0.30f);

            auto advance_phase = [](float& p, float dt) noexcept {
                p += dt;
                if (p >= 1.0f) {
                    p -= 1.0f;
                }
            };
            advance_phase(carrier_phase_a_, dt_a);
            advance_phase(carrier_phase_b_, dt_b);
            advance_phase(carrier_phase_fifth_, dt_5);
            advance_phase(carrier_phase_oct_, dt_8);

            const float saw_a = (2.0f * carrier_phase_a_ - 1.0f) - poly_blep(carrier_phase_a_, dt_a);
            const float saw_b = (2.0f * carrier_phase_b_ - 1.0f) - poly_blep(carrier_phase_b_, dt_b);
            const float saw_5 = (2.0f * carrier_phase_fifth_ - 1.0f) - poly_blep(carrier_phase_fifth_, dt_5);
            const float saw_8 = (2.0f * carrier_phase_oct_ - 1.0f) - poly_blep(carrier_phase_oct_, dt_8);

            const float unison_w = 1.0f - (profile.fifth_mix + profile.oct_mix);
            const float raw_carrier =
                ((unison_w * 0.55f) * saw_a + (unison_w * 0.45f) * saw_b +
                 profile.fifth_mix * saw_5 + profile.oct_mix * saw_8) * cur_voiced_;

            // Warm -6 dB/oct glottal spectral tilt removes abrasive buzz
            glottal_lp_ += (raw_carrier - glottal_lp_) * profile.glottal_alpha;
            const float glottal = glottal_lp_ * 1.65f;

            // Unity-gain parallel 3-formant resonator bank (zero clipping blowup!)
            const float b1 = step_svf_bp_unity(glottal, cur_f1_, cur_q1_, f1_svf_.ic1, f1_svf_.ic2);
            const float b2 = step_svf_bp_unity(glottal, cur_f2_, cur_q2_, f2_svf_.ic1, f2_svf_.ic2);
            const float b3 = step_svf_bp_unity(glottal, cur_f3_, cur_q3_, f3_svf_.ic1, f3_svf_.ic2);
            const float voiced_out = b1 * 0.92f + b2 * 0.78f + b3 * 0.42f;

            // Soft bandpass-shaped consonants
            const float raw_n = next_rng_noise(rng_state_);
            const float cons_out =
                step_svf_bp_unity(raw_n, cur_noise_hz_, 1.8f, noise_svf_.ic1, noise_svf_.ic2) *
                cur_noise_ * 0.58f;

            // Smooth post-LP keeps voice silky and pleasant in headphones
            const float pre_post = (voiced_out + cons_out) * 0.95f;
            post_lp_ += (pre_post - post_lp_) * profile.post_lp_alpha;
            dry = std::tanh(post_lp_ * profile.drive) * profile.output_gain;

            ++seg_sample_;
            ++total_samples_;
            if (seg_sample_ >= seg_dur) {
                seg_sample_ = 0u;
                ++seg_index_;
                if (seg_index_ >= script_len) {
                    active_ = false;
                }
            }
        }
    }

    // Subtle warm cyber stinger chord behind FIGHT! / GAME! / Ultimates
    if (stinger_env_ > 0.0005f) {
        const bool is_fight = (!is_callout_ && active_cue_ == AnnouncerCue::Fight);
        const float f1 = is_callout_ ? (146.83f * profile.pitch_scale) : (is_fight ? 146.83f : 220.0f);
        const float f2 = is_callout_ ? (220.00f * profile.pitch_scale) : (is_fight ? 220.00f : 146.83f);
        stinger_phase_1_ += f1 * kInvSr;
        if (stinger_phase_1_ >= 1.0f) {
            stinger_phase_1_ -= 1.0f;
        }
        stinger_phase_2_ += f2 * kInvSr;
        if (stinger_phase_2_ >= 1.0f) {
            stinger_phase_2_ -= 1.0f;
        }
        const float s1 = std::sin(stinger_phase_1_ * kTwoPi);
        const float s2 = std::sin(stinger_phase_2_ * kTwoPi);
        const float st_gain = stinger_env_ * (is_callout_ ? 0.055f : 0.09f);
        stinger_l = (s1 * 0.72f + s2 * 0.35f) * st_gain;
        stinger_r = (s1 * 0.35f + s2 * 0.72f) * st_gain;
        stinger_env_ *= 0.99982f;
    }

    // Smooth music ducking envelope (announcer ~0.48, callouts lighter ~0.20..0.25)
    const float target_duck = active_ ? profile.duck_target : 0.0f;
    const float duck_rate = active_ ? kDuckAttack : kDuckRelease;
    duck_env_ += (target_duck - duck_env_) * std::min(1.0f, duck_rate * 3.5f);
    if (duck_env_ < 1e-5f) {
        duck_env_ = 0.0f;
    }

    // Lush subtle stereo arena widening (smooth Haas taps, per-fighter robotic comb resonance)
    constexpr std::size_t kHaasL = 360u;     // ~7.5 ms left arena reflection
    constexpr std::size_t kHaasR = 576u;     // ~12.0 ms right arena reflection
    const std::size_t idx_comb = (delay_write_ + kDelaySamples - profile.comb_tap) % kDelaySamples;
    const std::size_t idx_l = (delay_write_ + kDelaySamples - kHaasL) % kDelaySamples;
    const std::size_t idx_r = (delay_write_ + kDelaySamples - kHaasR) % kDelaySamples;

    delay_l_[delay_write_] = std::clamp(dry + profile.comb_fb * delay_l_[idx_comb], -1.0f, 1.0f);
    delay_r_[delay_write_] = std::clamp(dry + (profile.comb_fb * 0.92f) * delay_r_[idx_comb], -1.0f, 1.0f);
    delay_write_ = (delay_write_ + 1u) % kDelaySamples;

    const float mix_l = dry * 0.80f + delay_l_[idx_l] * 0.22f + stinger_l;
    const float mix_r = dry * 0.78f + delay_r_[idx_r] * 0.24f + stinger_r;
    out_l = std::isfinite(mix_l) ? std::clamp(mix_l, -1.0f, 1.0f) : 0.0f;
    out_r = std::isfinite(mix_r) ? std::clamp(mix_r, -1.0f, 1.0f) : 0.0f;
}

}  // namespace edgecase::app
