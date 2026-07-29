// jaw-mp3 — a minimal command-line MP3 encoder built on LAME.
//
// Copyright (C) 2026 Marcus Kestler
//
// This program is free software; you can redistribute it and/or modify it under
// the terms of the GNU Lesser General Public License as published by the Free
// Software Foundation; either version 2.1 of the License, or (at your option)
// any later version. See the LICENSE file for the full text.
//
// ---------------------------------------------------------------------------
//
// Why this exists: LAME is LGPL-2.1, and §6 of that licence requires that a
// proprietary program linking it leave users able to substitute their own build
// of the library. Inside a signed MSIX package (and inside a Mac App Store
// bundle) that is not possible — the package's code-integrity catalogue covers
// every binary in it, so a replaced DLL fails validation and the app will not
// launch. Moving the encoder into a separate program sidesteps the problem
// rather than papering over it: a distinct executable talking over a process
// boundary is not a "work that uses the Library", so §6 never attaches to the
// calling application. This program *is* LGPL, and its complete source is
// published, which is all the licence asks of it.
//
// Consequently: no dependency here may be incompatible with the LGPL. In
// particular this file deliberately does not use JUCE (dual AGPL/commercial),
// which is why it re-implements the small amount of I/O it needs.

#include <lame/lame.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{

constexpr const char* kVersion = "1.0.1";

// Frames per encode call. Matches the block size the caller was using when this
// ran in-process, so the sequence of lame_encode_buffer_ieee_float calls — and
// therefore the bytes LAME emits — is unchanged.
constexpr int kBlockFrames = 8192;

struct Options
{
    std::string in;
    std::string out;
    int         rate        = 0;
    int         channels    = 0;
    std::string mode        = "cbr";   // cbr | abr | vbr
    int         bitrateKbps = 192;     // CBR / ABR target
    int         vbrQuality  = 2;       // VBR: 0 (best) .. 9 (smallest)
    std::string stereo      = "joint"; // joint | stereo
};

void fail (const std::string& message)
{
    std::fprintf (stderr, "%s\n", message.c_str());
}

void usage()
{
    std::fprintf (stderr,
        "jaw-mp3 %s — encode raw float32 PCM to MP3 using LAME.\n\n"
        "Usage:\n"
        "  jaw-mp3 --in <raw.f32> --out <file.mp3> --rate <hz> --channels <1|2>\n"
        "          --mode cbr|abr|vbr [--bitrate <kbps>] [--vbr-q <0..9>]\n"
        "          [--stereo joint|stereo]\n"
        "  jaw-mp3 --version\n\n"
        "--in is raw interleaved 32-bit float samples in native byte order, with no\n"
        "header; the frame count is derived from the file size. Errors are reported\n"
        "on stderr and signalled by a non-zero exit status.\n",
        kVersion);
}

/** Parse argv into `opts`. Returns false (having reported why) on anything
    malformed — an unrecognised flag included, since silently ignoring one would
    let a caller think it had requested VBR and get CBR. */
bool parseArgs (int argc, char** argv, Options& opts)
{
    // Every flag here takes exactly one value, which keeps this loop trivial.
    auto needValue = [argc, argv] (int i, const char* flag, std::string& out) -> bool
    {
        if (i + 1 >= argc)
        {
            fail (std::string ("Missing value for ") + flag + ".");
            return false;
        }
        out = argv[i + 1];
        return true;
    };

    for (int i = 1; i < argc; ++i)
    {
        const std::string flag = argv[i];
        std::string value;

        if (flag == "--version")
        {
            std::printf ("jaw-mp3 %s lame %s\n", kVersion, get_lame_version());
            std::exit (0);
        }
        if (flag == "--help" || flag == "-h")
        {
            usage();
            std::exit (0);
        }

        if      (flag == "--in")       { if (! needValue (i, "--in", opts.in))            return false; }
        else if (flag == "--out")      { if (! needValue (i, "--out", opts.out))          return false; }
        else if (flag == "--mode")     { if (! needValue (i, "--mode", opts.mode))        return false; }
        else if (flag == "--stereo")   { if (! needValue (i, "--stereo", opts.stereo))    return false; }
        else if (flag == "--rate")     { if (! needValue (i, "--rate", value))            return false;
                                         opts.rate = std::atoi (value.c_str()); }
        else if (flag == "--channels") { if (! needValue (i, "--channels", value))        return false;
                                         opts.channels = std::atoi (value.c_str()); }
        else if (flag == "--bitrate")  { if (! needValue (i, "--bitrate", value))         return false;
                                         opts.bitrateKbps = std::atoi (value.c_str()); }
        else if (flag == "--vbr-q")    { if (! needValue (i, "--vbr-q", value))           return false;
                                         opts.vbrQuality = std::atoi (value.c_str()); }
        else
        {
            fail ("Unrecognised option: " + flag);
            return false;
        }

        ++i; // skip the value
    }

    if (opts.in.empty() || opts.out.empty())
    {
        fail ("Both --in and --out are required.");
        return false;
    }
    if (opts.rate <= 0)
    {
        fail ("--rate must be a positive sample rate in Hz.");
        return false;
    }
    if (opts.channels != 1 && opts.channels != 2)
    {
        fail ("--channels must be 1 or 2.");
        return false;
    }
    if (opts.mode != "cbr" && opts.mode != "abr" && opts.mode != "vbr")
    {
        fail ("--mode must be cbr, abr or vbr.");
        return false;
    }
    if (opts.stereo != "joint" && opts.stereo != "stereo")
    {
        fail ("--stereo must be joint or stereo.");
        return false;
    }

    return true;
}

int clamp (int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

} // namespace

int main (int argc, char** argv)
{
    Options opts;
    if (! parseArgs (argc, argv, opts))
        return 2;

    std::ifstream in (opts.in, std::ios::binary | std::ios::ate);
    if (! in)
    {
        fail ("Could not open the input data: " + opts.in);
        return 3;
    }

    const std::streamoff inBytes    = in.tellg();
    const int            bytesPerFrame = opts.channels * (int) sizeof (float);
    const std::int64_t   numFrames  = (std::int64_t) inBytes / bytesPerFrame;
    in.seekg (0, std::ios::beg);

    if (numFrames <= 0)
    {
        fail ("Nothing to encode.");
        return 4;
    }

    lame_t lame = lame_init();
    if (lame == nullptr)
    {
        fail ("Could not initialise the MP3 encoder.");
        return 5;
    }
    // RAII: close the encoder on every exit path.
    struct LameGuard { lame_t l; ~LameGuard() { if (l) lame_close (l); } } guard { lame };

    lame_set_num_channels   (lame, opts.channels);
    lame_set_in_samplerate  (lame, opts.rate);
    lame_set_out_samplerate (lame, opts.rate);
    lame_set_quality        (lame, 2); // 2 = high-quality/near-best encoder effort

    if (opts.channels == 1)
        lame_set_mode (lame, MONO);
    else
        lame_set_mode (lame, opts.stereo == "stereo" ? STEREO : JOINT_STEREO);

    // MPEG-2/2.5 (sample rates below 32 kHz) cannot exceed 160 kbps; a higher
    // request would make lame_init_params fail. Clamp defensively so the encoder
    // is correct even when driven by hand.
    const bool lowRate    = opts.rate < 32000;
    const int  cbrBitrate = lowRate ? (opts.bitrateKbps < 160 ? opts.bitrateKbps : 160)
                                    : opts.bitrateKbps;

    if (opts.mode == "cbr")
    {
        lame_set_VBR   (lame, vbr_off);
        lame_set_brate (lame, cbrBitrate);
    }
    else if (opts.mode == "abr")
    {
        lame_set_VBR                   (lame, vbr_abr);
        lame_set_VBR_mean_bitrate_kbps (lame, cbrBitrate);
    }
    else
    {
        lame_set_VBR   (lame, vbr_mtrh);
        lame_set_VBR_q (lame, clamp (opts.vbrQuality, 0, 9));
    }

    if (lame_init_params (lame) < 0)
    {
        fail ("Invalid MP3 encoder settings.");
        return 6;
    }

    std::ofstream out (opts.out, std::ios::binary | std::ios::trunc);
    if (! out)
    {
        fail ("Could not open for writing: " + opts.out);
        return 7;
    }

    // LAME's recommended worst-case output size for a block of PCM.
    const int mp3BufSize = (int) (1.25 * kBlockFrames) + 7200;
    std::vector<unsigned char> mp3Buf ((size_t) mp3BufSize);

    // Interleaved on the wire, planar into LAME. Reading in blocks rather than
    // slurping the file keeps peak memory flat regardless of how long the audio
    // is — a 10-minute stereo take at 48 kHz is a 230 MB input.
    std::vector<float> interleaved ((size_t) kBlockFrames * (size_t) opts.channels);
    std::vector<float> left  ((size_t) kBlockFrames);
    std::vector<float> right ((size_t) kBlockFrames);

    for (std::int64_t pos = 0; pos < numFrames; pos += kBlockFrames)
    {
        const int n = (int) ((numFrames - pos) < kBlockFrames ? (numFrames - pos) : kBlockFrames);

        if (! in.read (reinterpret_cast<char*> (interleaved.data()),
                       (std::streamsize) n * bytesPerFrame))
        {
            fail ("Could not read the input data (truncated?).");
            return 8;
        }

        for (int i = 0; i < n; ++i)
        {
            left[(size_t) i]  = interleaved[(size_t) i * opts.channels];
            right[(size_t) i] = interleaved[(size_t) i * opts.channels + (opts.channels > 1 ? 1 : 0)];
        }

        const int bytes = lame_encode_buffer_ieee_float (lame, left.data(), right.data(), n,
                                                         mp3Buf.data(), mp3BufSize);
        if (bytes < 0)
        {
            fail ("MP3 encoding failed (code " + std::to_string (bytes) + ").");
            return 9;
        }
        if (bytes > 0 && ! out.write (reinterpret_cast<const char*> (mp3Buf.data()), bytes))
        {
            fail ("Could not write MP3 data.");
            return 10;
        }
    }

    const int flush = lame_encode_flush (lame, mp3Buf.data(), mp3BufSize);
    if (flush > 0 && ! out.write (reinterpret_cast<const char*> (mp3Buf.data()), flush))
    {
        fail ("Could not write final MP3 frame.");
        return 11;
    }

    // Overwrite the leading placeholder frame with the Xing/Info tag.
    //
    // Not optional. LAME reserves that frame during encoding and expects the caller to
    // fill it in afterwards (this is what lame_mp3_tags_fid does for FILE* callers).
    // Skip it and the file ships with an empty first frame and no duration table, so a
    // decoder has to guess the length from the first frame's bitrate — meaningless for
    // VBR, where it came out 16% short, and the resulting over-read makes the decoder
    // seek, which without a table splices the stream and audibly clicks.
    std::vector<unsigned char> tag (16384);
    const size_t tagSize = lame_get_lametag_frame (lame, tag.data(), tag.size());

    if (tagSize > tag.size())
    {
        fail ("The MP3 header frame did not fit its buffer.");
        return 13;
    }

    if (tagSize > 0)
    {
        out.seekp (0, std::ios::beg);
        if (! out.write (reinterpret_cast<const char*> (tag.data()), (std::streamsize) tagSize))
        {
            fail ("Could not write the MP3 header frame.");
            return 14;
        }
    }

    out.flush();
    if (! out)
    {
        fail ("Could not finalise: " + opts.out);
        return 12;
    }

    return 0;
}
