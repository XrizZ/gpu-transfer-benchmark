#pragma once
#include "CBenchmarkWindowWin32.h"

class CBenchmarkGL
{
public:
	CBenchmarkGL();
	~CBenchmarkGL();
	void Run();

protected:
	static bool UploadTexturesFromPBOs();
	static bool InitPBOs();
	static bool InitTextures();
	static bool Init();

private:
	static void UpdateTexture();

	static CBenchmarkWindow* m_window;
	static unsigned char* m_pBuf;
	static GLuint* m_pboIds;
	static bool* m_currPBO;
	static bool m_textureInitedOnce;
	static GLubyte** m_gpuMemPtrArray;
	static GLuint* m_uploadPBOs;
	static GLuint m_gpuTimerQuery;
	static unsigned int m_warmupIterations;
};
