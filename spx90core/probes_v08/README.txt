Probes used in the v0.8 stage (not built by CMake). They read the user's ROM at run time and
contain no firmware data. Build each one against spx90core:
  g++ -O2 -std=c++17 -I../src -I. probe_X.cpp ../build/libspx90core.a -o probe_X
common.h: boot and recall with edited words (user memory 31-60 as carrier).
probe_mod rom prog [word value ...]: MOD rows of the 16 channels, active DSP coefficients
  and address words.
probe_env rom prog word v1 v2 ...: envelope rows of ch8 / ch9 against one parameter word.
probe_keys rom prog ...: keys after a recall and around a burst.
probe_keylog rom prog [word value ...]: log of the key writes and envelope rows on a burst.
probe_steps rom prog pages: displayed values, minimum / maximum (key held) and first steps of
  every parameter page.
probe_freeze rom prog key [word value ...]: FREEZE record / play through the panel (key 99 =
  FOOT TRIGGER on, REC READY, MEMORY TRIGGER jack).
