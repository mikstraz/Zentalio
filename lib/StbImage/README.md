# stb_image

`stb_image.h` version 2.30 from <https://github.com/nothings/stb>, commit
`013ac3beddff3dbffafd5177e7972067cd2b5083`:
<https://github.com/nothings/stb/blob/013ac3beddff3dbffafd5177e7972067cd2b5083/stb_image.h>.
It is in the public domain or under the MIT license, at the user's choice; the
full text is at the end of the header, and the MIT terms are also in
`licenses/borrowed-code.txt`.

The file is **modified**. Every change is marked `CrossPoint:`.

- With `STBI_CROSSPOINT_LUMA_ONLY` defined, a progressive JPEG asked for as one
  gray channel keeps only its brightness plane: the colour scans are skipped
  and the coefficients are freed after the inverse transform. Peak memory is
  about three bytes per pixel instead of five to ten. The pixels are the same
  as the unmodified decoder gives. Without the macro, only the two fixes below
  change the decoder. The header then defines `STBI_CROSSPOINT_LUMA_ONLY_PATCH`;
  `ProgressiveJpeg.cpp` includes this copy by its path and does not build
  without that mark, because its memory estimate is only right for this copy
  (the simulator carries an unmodified `stb_image.h` of its own).
- Two fixes from stb_image 2.34: a file with a bad marker fails, and so does a
  file without a scan. Version 2.30 reported success for both, for a
  progressive image with an output that was never filled.

The other JPEG changes of 2.34 are not taken: coefficients cleared when they
are allocated, an early exit when the data ends, and renamed SIMD macros.

Only the JPEG decoder is built (`lib/JpegToBmpConverter/ProgressiveJpeg.cpp`),
and only where `CROSSPOINT_JPEG_FULL_PROGRESSIVE` is 1 (the Metalio E-Ink4-Plus
builds). It decodes progressive JPEG covers in full for the library
thumbnails. The streaming decoder (JPEGDEC) can only decode them at one eighth
of their size.
