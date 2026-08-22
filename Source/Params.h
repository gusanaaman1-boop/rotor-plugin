#pragma once

namespace rotor::id
{
inline constexpr const char* position = "position"; // 0 master, 1 kick+bass group
inline constexpr const char* source   = "source";   // 0 stereo L/R, 1 mid/side
inline constexpr const char* bands    = "bands";    // 0 = 1/3 oct, 1 = 1/6 oct, 2 = 1/12 oct
inline constexpr const char* avg      = "avg";      // slow averaging on/off
inline constexpr const char* hold     = "hold";     // worst-moment peak hold on/off
inline constexpr const char* cohDim   = "cohdim";   // dim bars by coherence
inline constexpr const char* lowZoom  = "lowzoom";  // 20-120 Hz per-bin view (long FFT)
} // namespace rotor::id
