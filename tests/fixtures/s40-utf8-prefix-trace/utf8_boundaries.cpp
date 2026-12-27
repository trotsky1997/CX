// SPDX-License-Identifier: Apache-2.0
#include "support/utf8_prefix_length.h"

// Actual production prefix-length helper. Each direct four-byte owner is
// distinct; trailing bytes and the explicit available extent are meaningful.
int main() {
    {
        unsigned char bytes[4]={0x00,0xff,0xff,0xff};
        if (utf8_prefix_length(bytes,4u)!=1u) return 1;
        if (bytes[0]!=0x00) return 1;
        if (bytes[1]!=0xff) return 1;
        if (bytes[2]!=0xff) return 1;
        if (bytes[3]!=0xff) return 1;
    }
    {
        unsigned char bytes[4]={0x7f,0x99,0x00,0xff};
        if (utf8_prefix_length(bytes,1u)!=1u) return 2;
        if (bytes[0]!=0x7f) return 2;
        if (bytes[1]!=0x99) return 2;
        if (bytes[2]!=0x00) return 2;
        if (bytes[3]!=0xff) return 2;
    }
    {
        unsigned char bytes[4]={0xc2,0x80,0xf5,0xff};
        if (utf8_prefix_length(bytes,2u)!=2u) return 3;
        if (bytes[0]!=0xc2) return 3;
        if (bytes[1]!=0x80) return 3;
        if (bytes[2]!=0xf5) return 3;
        if (bytes[3]!=0xff) return 3;
    }
    {
        unsigned char bytes[4]={0xdf,0xbf,0xff,0xff};
        if (utf8_prefix_length(bytes,4u)!=2u) return 4;
        if (bytes[0]!=0xdf) return 4;
        if (bytes[1]!=0xbf) return 4;
        if (bytes[2]!=0xff) return 4;
        if (bytes[3]!=0xff) return 4;
    }
    {
        unsigned char bytes[4]={0xe0,0xa0,0x80,0x7f};
        if (utf8_prefix_length(bytes,3u)!=3u) return 5;
        if (bytes[0]!=0xe0) return 5;
        if (bytes[1]!=0xa0) return 5;
        if (bytes[2]!=0x80) return 5;
        if (bytes[3]!=0x7f) return 5;
    }
    {
        unsigned char bytes[4]={0xed,0x9f,0xbf,0x00};
        if (utf8_prefix_length(bytes,3u)!=3u) return 6;
        if (bytes[0]!=0xed) return 6;
        if (bytes[1]!=0x9f) return 6;
        if (bytes[2]!=0xbf) return 6;
        if (bytes[3]!=0x00) return 6;
    }
    {
        unsigned char bytes[4]={0xee,0x80,0x80,0xff};
        if (utf8_prefix_length(bytes,4u)!=3u) return 7;
        if (bytes[0]!=0xee) return 7;
        if (bytes[1]!=0x80) return 7;
        if (bytes[2]!=0x80) return 7;
        if (bytes[3]!=0xff) return 7;
    }
    {
        unsigned char bytes[4]={0xef,0xbf,0xbf,0x80};
        if (utf8_prefix_length(bytes,3u)!=3u) return 8;
        if (bytes[0]!=0xef) return 8;
        if (bytes[1]!=0xbf) return 8;
        if (bytes[2]!=0xbf) return 8;
        if (bytes[3]!=0x80) return 8;
    }
    {
        unsigned char bytes[4]={0xf0,0x90,0x80,0x80};
        if (utf8_prefix_length(bytes,4u)!=4u) return 9;
        if (bytes[0]!=0xf0) return 9;
        if (bytes[1]!=0x90) return 9;
        if (bytes[2]!=0x80) return 9;
        if (bytes[3]!=0x80) return 9;
    }
    {
        unsigned char bytes[4]={0xf4,0x8f,0xbf,0xbf};
        if (utf8_prefix_length(bytes,4u)!=4u) return 10;
        if (bytes[0]!=0xf4) return 10;
        if (bytes[1]!=0x8f) return 10;
        if (bytes[2]!=0xbf) return 10;
        if (bytes[3]!=0xbf) return 10;
    }
    {
        unsigned char bytes[4]={0xf1,0x80,0x80,0x80};
        if (utf8_prefix_length(bytes,4u)!=4u) return 11;
        if (bytes[0]!=0xf1) return 11;
        if (bytes[1]!=0x80) return 11;
        if (bytes[2]!=0x80) return 11;
        if (bytes[3]!=0x80) return 11;
    }
    {
        unsigned char bytes[4]={0xf3,0xbf,0xbf,0xbf};
        if (utf8_prefix_length(bytes,4u)!=4u) return 12;
        if (bytes[0]!=0xf3) return 12;
        if (bytes[1]!=0xbf) return 12;
        if (bytes[2]!=0xbf) return 12;
        if (bytes[3]!=0xbf) return 12;
    }
    {
        unsigned char bytes[4]={0xbf,0x80,0x80,0x80};
        if (utf8_prefix_length(bytes,4u)!=0u) return 13;
        if (bytes[0]!=0xbf) return 13;
        if (bytes[1]!=0x80) return 13;
        if (bytes[2]!=0x80) return 13;
        if (bytes[3]!=0x80) return 13;
    }
    {
        unsigned char bytes[4]={0xc1,0xbf,0x00,0x00};
        if (utf8_prefix_length(bytes,2u)!=0u) return 14;
        if (bytes[0]!=0xc1) return 14;
        if (bytes[1]!=0xbf) return 14;
        if (bytes[2]!=0x00) return 14;
        if (bytes[3]!=0x00) return 14;
    }
    {
        unsigned char bytes[4]={0xc2,0x7f,0x00,0x00};
        if (utf8_prefix_length(bytes,2u)!=0u) return 15;
        if (bytes[0]!=0xc2) return 15;
        if (bytes[1]!=0x7f) return 15;
        if (bytes[2]!=0x00) return 15;
        if (bytes[3]!=0x00) return 15;
    }
    {
        unsigned char bytes[4]={0xdf,0xc0,0x00,0x00};
        if (utf8_prefix_length(bytes,2u)!=0u) return 16;
        if (bytes[0]!=0xdf) return 16;
        if (bytes[1]!=0xc0) return 16;
        if (bytes[2]!=0x00) return 16;
        if (bytes[3]!=0x00) return 16;
    }
    {
        unsigned char bytes[4]={0xe0,0x9f,0xbf,0x00};
        if (utf8_prefix_length(bytes,3u)!=0u) return 17;
        if (bytes[0]!=0xe0) return 17;
        if (bytes[1]!=0x9f) return 17;
        if (bytes[2]!=0xbf) return 17;
        if (bytes[3]!=0x00) return 17;
    }
    {
        unsigned char bytes[4]={0xed,0xa0,0x80,0x00};
        if (utf8_prefix_length(bytes,3u)!=0u) return 18;
        if (bytes[0]!=0xed) return 18;
        if (bytes[1]!=0xa0) return 18;
        if (bytes[2]!=0x80) return 18;
        if (bytes[3]!=0x00) return 18;
    }
    {
        unsigned char bytes[4]={0xed,0xbf,0xbf,0x00};
        if (utf8_prefix_length(bytes,3u)!=0u) return 19;
        if (bytes[0]!=0xed) return 19;
        if (bytes[1]!=0xbf) return 19;
        if (bytes[2]!=0xbf) return 19;
        if (bytes[3]!=0x00) return 19;
    }
    {
        unsigned char bytes[4]={0xee,0x80,0xc0,0x00};
        if (utf8_prefix_length(bytes,3u)!=0u) return 20;
        if (bytes[0]!=0xee) return 20;
        if (bytes[1]!=0x80) return 20;
        if (bytes[2]!=0xc0) return 20;
        if (bytes[3]!=0x00) return 20;
    }
    {
        unsigned char bytes[4]={0xf0,0x8f,0xbf,0xbf};
        if (utf8_prefix_length(bytes,4u)!=0u) return 21;
        if (bytes[0]!=0xf0) return 21;
        if (bytes[1]!=0x8f) return 21;
        if (bytes[2]!=0xbf) return 21;
        if (bytes[3]!=0xbf) return 21;
    }
    {
        unsigned char bytes[4]={0xf4,0x90,0x80,0x80};
        if (utf8_prefix_length(bytes,4u)!=0u) return 22;
        if (bytes[0]!=0xf4) return 22;
        if (bytes[1]!=0x90) return 22;
        if (bytes[2]!=0x80) return 22;
        if (bytes[3]!=0x80) return 22;
    }
    {
        unsigned char bytes[4]={0xf5,0x80,0x80,0x80};
        if (utf8_prefix_length(bytes,4u)!=0u) return 23;
        if (bytes[0]!=0xf5) return 23;
        if (bytes[1]!=0x80) return 23;
        if (bytes[2]!=0x80) return 23;
        if (bytes[3]!=0x80) return 23;
    }
    {
        unsigned char bytes[4]={0xf1,0x80,0x80,0x7f};
        if (utf8_prefix_length(bytes,4u)!=0u) return 24;
        if (bytes[0]!=0xf1) return 24;
        if (bytes[1]!=0x80) return 24;
        if (bytes[2]!=0x80) return 24;
        if (bytes[3]!=0x7f) return 24;
    }
    {
        unsigned char bytes[4]={0xc2,0x80,0x00,0x00};
        if (utf8_prefix_length(bytes,1u)!=0u) return 25;
        if (bytes[0]!=0xc2) return 25;
        if (bytes[1]!=0x80) return 25;
        if (bytes[2]!=0x00) return 25;
        if (bytes[3]!=0x00) return 25;
    }
    {
        unsigned char bytes[4]={0xe0,0xa0,0x80,0x00};
        if (utf8_prefix_length(bytes,2u)!=0u) return 26;
        if (bytes[0]!=0xe0) return 26;
        if (bytes[1]!=0xa0) return 26;
        if (bytes[2]!=0x80) return 26;
        if (bytes[3]!=0x00) return 26;
    }
    {
        unsigned char bytes[4]={0xf4,0x8f,0xbf,0xbf};
        if (utf8_prefix_length(bytes,3u)!=0u) return 27;
        if (bytes[0]!=0xf4) return 27;
        if (bytes[1]!=0x8f) return 27;
        if (bytes[2]!=0xbf) return 27;
        if (bytes[3]!=0xbf) return 27;
    }
    {
        unsigned char bytes[4]={0xe0,0x9f,0xbf,0x00};
        if (utf8_prefix_length(bytes,2u)!=0u) return 28;
        if (bytes[0]!=0xe0) return 28;
        if (bytes[1]!=0x9f) return 28;
        if (bytes[2]!=0xbf) return 28;
        if (bytes[3]!=0x00) return 28;
    }
    {
        unsigned char bytes[4]={0x41,0x42,0x43,0x44};
        if (utf8_prefix_length(bytes,0u)!=0u) return 29;
        if (bytes[0]!=0x41) return 29;
        if (bytes[1]!=0x42) return 29;
        if (bytes[2]!=0x43) return 29;
        if (bytes[3]!=0x44) return 29;
    }
    {
        unsigned char bytes[4]={0xf0,0x90,0x80,0x80};
        if (utf8_prefix_length(bytes,5u)!=0u) return 30;
        if (bytes[0]!=0xf0) return 30;
        if (bytes[1]!=0x90) return 30;
        if (bytes[2]!=0x80) return 30;
        if (bytes[3]!=0x80) return 30;
    }
    {
        unsigned char bytes[4]={0xe0,0xa0,0x80,0x00};
        if (utf8_prefix_length(bytes,4u)!=3u) return 31;
        if (bytes[0]!=0xe0) return 31;
        if (bytes[1]!=0xa0) return 31;
        if (bytes[2]!=0x80) return 31;
        if (bytes[3]!=0x00) return 31;
    }
    {
        unsigned char bytes[4]={0xf4,0x80,0x80,0x80};
        if (utf8_prefix_length(bytes,4u)!=4u) return 32;
        if (bytes[0]!=0xf4) return 32;
        if (bytes[1]!=0x80) return 32;
        if (bytes[2]!=0x80) return 32;
        if (bytes[3]!=0x80) return 32;
    }
    return 42;
}
