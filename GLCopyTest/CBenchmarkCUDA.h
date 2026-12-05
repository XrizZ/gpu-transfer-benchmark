#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "glew\include\GL\glew.h"
#include <cuda_runtime.h>
#include <cuda_gl_interop.h>
#include "CBenchmarkWindowWin32.h"

class CBenchmarkCUDA
{
public:
	static cudaGraphicsResource_t* m_cudaGraphicsResources;

	CBenchmarkCUDA();
	~CBenchmarkCUDA();

	void Run();

protected:
	static bool CopyTextureCuda();
	static bool Init();
	static bool InitPBOs();
	static bool InitTextures();
	static bool InitCUDA();
	static void UpdateTexture();
	static bool TestHostToDeviceTransfer();

	private:

	static CBenchmarkWindow* m_window;
	static GLuint* m_pboIds;

	static int m_deviceID;
	static cudaEvent_t m_cudaTransferStart;
	static cudaEvent_t m_cudaTransferStop;

	static unsigned char *m_hostData;
	static bool m_textureInitedOnce;
};