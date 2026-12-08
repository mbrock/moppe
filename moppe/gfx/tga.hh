#ifndef MOPPE_GFX_TGA_HH
#define MOPPE_GFX_TGA_HH

// TGA Loader - 16/11/04 Codehead

#include <cstddef>
#include <fstream>
#include <iostream>
#include <vector>

namespace tga_image {
#define IMG_OK 0x1
#define IMG_ERR_NO_FILE 0x2
#define IMG_ERR_MEM_FAIL 0x4
#define IMG_ERR_BAD_FORMAT 0x8
#define IMG_ERR_UNSUPPORTED 0x40

  class TGAImg {
  public:
    TGAImg ();
    ~TGAImg () = default;
    TGAImg (const TGAImg&) = delete;
    TGAImg& operator= (const TGAImg&) = delete;
    int Load (const char* szFilename);
    int GetBPP ();
    int GetWidth ();
    int GetHeight ();
    unsigned char* GetImg ();     // Return a pointer to image data
    unsigned char* GetPalette (); // Return a pointer to VGA palette

  private:
    int iWidth, iHeight, iBPP;
    std::size_t lImageSize;
    unsigned char bEnc;
    std::vector<unsigned char> m_image;
    std::vector<unsigned char> m_palette;
    std::vector<unsigned char> m_data;

    // Internal workers
    int ReadHeader ();
    int LoadRawData ();
    int LoadTgaRLEData ();
    int LoadTgaPalette ();
    void BGRtoRGB ();
    void FlipImg ();
  };
}

#endif
