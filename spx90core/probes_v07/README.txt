Probes used in the v0.7 stage (not built by CMake). They read the user's ROM at run time
and contain no firmware data. Build each one against spx90core:
  g++ -O2 -std=c++17 -I../src probe_X.cpp ../build/libspx90core.a -o probe_X
probe_lists / probe_range / probe_range2 / probe_word: panel values (frequency lists,
ranges, encoding of REV TIME and RELEASE words). probe_coef / probe_multi + peqfit*.py:
active DSP coefficients (PEQ design law, HIGH of the delays). probe_rg: output envelope
of REVERB & GATE in ROM mode.
