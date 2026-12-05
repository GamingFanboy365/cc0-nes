/*
 * Zerocart - minimal PNG writer (uncompressed, 8-bit RGB)
 *
 * Written in 2026 by the Zerocart contributors.
 * To the extent possible under law, the author(s) have dedicated all copyright
 * and related and neighboring rights to this software to the public domain
 * worldwide. This software is distributed without any warranty.
 * See the LICENSE file or <https://creativecommons.org/publicdomain/zero/1.0/>.
 *
 * PNG requires zlib-format data, but zlib allows "stored" (uncompressed)
 * blocks, so no compression library is needed. Files are larger than usual
 * (about 180 KB for one 256x240 frame), which is fine for screenshots.
 */
#include "png.h"

#include <stdio.h>
#include <stdlib.h>

static uint32_t crc_table[256];

static void crc_init(void)
{
    uint32_t n, k;
    for (n = 0; n < 256u; n++) {
        uint32_t c = n;
        for (k = 0; k < 8u; k++)
            c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
}

static uint32_t crc_update(uint32_t crc, const unsigned char *buf, size_t len)
{
    size_t i;
    for (i = 0; i < len; i++)
        crc = crc_table[(crc ^ buf[i]) & 0xFFu] ^ (crc >> 8);
    return crc;
}

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static int write_chunk(FILE *f, const char *type, const unsigned char *data, size_t len)
{
    unsigned char header[8];
    unsigned char trailer[4];
    uint32_t crc;

    put32(header, (uint32_t)len);
    header[4] = (unsigned char)type[0];
    header[5] = (unsigned char)type[1];
    header[6] = (unsigned char)type[2];
    header[7] = (unsigned char)type[3];
    crc = crc_update(0xFFFFFFFFu, header + 4, 4);
    crc = crc_update(crc, data, len);
    put32(trailer, crc ^ 0xFFFFFFFFu);

    return fwrite(header, 1, 8, f) == 8
        && (len == 0 || fwrite(data, 1, len, f) == len)
        && fwrite(trailer, 1, 4, f) == 4;
}

int png_write_rgb(const char *path, const uint32_t *pixels, unsigned width, unsigned height)
{
    static const unsigned char signature[8] = { 137, 'P', 'N', 'G', '\r', '\n', 26, '\n' };
    size_t row_bytes = (size_t)width * 3u + 1u; /* filter byte + RGB */
    size_t raw_size = row_bytes * height;
    size_t blocks = (raw_size + 65534u) / 65535u;
    size_t zsize = 2u + raw_size + blocks * 5u + 4u;
    unsigned char *raw, *z, *out;
    unsigned char ihdr[13];
    uint32_t a = 1, b = 0;
    size_t i, pos;
    unsigned x, y;
    FILE *f;
    int ok;

    raw = (unsigned char *)malloc(raw_size);
    z = (unsigned char *)malloc(zsize);
    if (!raw || !z) {
        free(raw);
        free(z);
        return -1;
    }

    for (y = 0; y < height; y++) {
        unsigned char *row = raw + y * row_bytes;
        row[0] = 0; /* no filter */
        for (x = 0; x < width; x++) {
            uint32_t p = pixels[y * width + x];
            row[1 + x * 3] = (unsigned char)(p >> 16);
            row[2 + x * 3] = (unsigned char)(p >> 8);
            row[3 + x * 3] = (unsigned char)p;
        }
    }

    /* zlib stream of stored blocks, then the Adler-32 checksum. */
    out = z;
    *out++ = 0x78;
    *out++ = 0x01;
    for (pos = 0; pos < raw_size;) {
        size_t n = raw_size - pos > 65535u ? 65535u : raw_size - pos;
        *out++ = (unsigned char)(pos + n == raw_size ? 1 : 0);
        *out++ = (unsigned char)(n & 0xFFu);
        *out++ = (unsigned char)(n >> 8);
        *out++ = (unsigned char)(~n & 0xFFu);
        *out++ = (unsigned char)((~n >> 8) & 0xFFu);
        for (i = 0; i < n; i++) {
            unsigned char c = raw[pos + i];
            *out++ = c;
            a = (a + c) % 65521u;
            b = (b + a) % 65521u;
        }
        pos += n;
    }
    put32(out, (b << 16) | a);
    out += 4;

    put32(ihdr, width);
    put32(ihdr + 4, height);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 2;  /* RGB */
    ihdr[10] = 0; /* deflate */
    ihdr[11] = 0; /* standard filters */
    ihdr[12] = 0; /* no interlace */

    crc_init();
    f = fopen(path, "wb");
    ok = f != NULL
      && fwrite(signature, 1, 8, f) == 8
      && write_chunk(f, "IHDR", ihdr, sizeof ihdr)
      && write_chunk(f, "IDAT", z, (size_t)(out - z))
      && write_chunk(f, "IEND", NULL, 0);
    if (f && fclose(f) != 0)
        ok = 0;

    free(raw);
    free(z);
    return ok ? 0 : -1;
}
