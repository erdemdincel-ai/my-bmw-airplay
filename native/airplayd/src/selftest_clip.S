/* SPDX-License-Identifier: GPL-3.0-or-later
 * The self-test clip in the program: the Store installs a service tool's
 * program alone (mgu-updater packService). 4 s of 1280x720 H.264 High
 * profile at 30 fps, no B frames, SPS and PPS at each key frame, made by
 * ffmpeg (README.md "Self-test clip"). */
    .section .rodata
    .global apd_selftest_clip
    .global apd_selftest_clip_end
    .balign 16
apd_selftest_clip:
    .incbin "test/data/selftest.h264"
apd_selftest_clip_end:
    .section .note.GNU-stack,"",@progbits
