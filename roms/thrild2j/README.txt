Thrill Drive 2 (ver JAA), MAME set "thrild2j".
Note: Japanese version.
Note: Same control layout as GTI Club 2 (MAME: K-type steering wheel with a force-feedback motor, and a handbrake); the calibration uses the GTI Club 2 script, with the motor model (RT_FFB_WHEEL).

Put these files in this folder:

  a41a02.chd        SHA1 bbb71e23bddfa07dfa30b6565a35befd82b055b8 (the CHD's internal SHA1)
                    (shared with roms/thrild2a/: one copy in either folder is enough)
  a41jaa_nvram.u39  SHA1 085f40816befde993069f56fdd5f8bd6ccfcf301

Also needed: roms/kviper/ (941b01.u25, ds2430.u3).
Check with: make check GAME=thrild2j
