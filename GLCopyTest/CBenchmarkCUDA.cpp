#include "CBenchmarkCUDA.h"
#include "CMainAppWin32.h"
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <cstdlib>
#include <ctime>

namespace
{
void CheckCudaError(cudaError_t error, const char* expression, const char* file, int line)
{
	if (error != cudaSuccess)
	{
		std::fprintf(stderr, "%s failed at %s:%d: %s\n", expression, file, line, cudaGetErrorString(error));
		std::exit(EXIT_FAILURE);
	}
}
}

#define checkCudaErrors(expression) CheckCudaError((expression), #expression, __FILE__, __LINE__)
#define SDK_CHECK_ERROR_GL() do { const GLenum error = glGetError(); if (error != GL_NO_ERROR) { std::fprintf(stderr, "OpenGL error 0x%X at %s:%d\n", static_cast<unsigned int>(error), __FILE__, __LINE__); std::exit(EXIT_FAILURE); } } while (false)

CBenchmarkWindow* CBenchmarkCUDA::m_window;
GLuint* CBenchmarkCUDA::m_pboIds;
cudaGraphicsResource_t* CBenchmarkCUDA::m_cudaGraphicsResources;
int CBenchmarkCUDA::m_deviceID;
cudaEvent_t CBenchmarkCUDA::m_cudaTransferStart = nullptr;
cudaEvent_t CBenchmarkCUDA::m_cudaTransferStop = nullptr;
unsigned char *CBenchmarkCUDA::m_hostData;
bool CBenchmarkCUDA::m_textureInitedOnce;

CBenchmarkCUDA::CBenchmarkCUDA()
{
	m_window = CBenchmarkWindow::GetActiveWindow();
	m_hostData = NULL;
	m_cudaGraphicsResources = NULL;
	m_pboIds = NULL;
	m_deviceID = -1;
	m_textureInitedOnce = false;
}

CBenchmarkCUDA::~CBenchmarkCUDA()
{
	if (m_deviceID >= 0)
		checkCudaErrors(cudaSetDevice(m_deviceID));
	if (m_cudaGraphicsResources)
	{
		checkCudaErrors(cudaDeviceSynchronize());
		for (int i = 0; i < theApp->m_numTextures; ++i)
		{
			if (m_cudaGraphicsResources[i])
				checkCudaErrors(cudaGraphicsUnregisterResource(m_cudaGraphicsResources[i]));
		}
		delete[] m_cudaGraphicsResources;
		m_cudaGraphicsResources = NULL;
	}
	if (m_cudaTransferStart)
	{
		checkCudaErrors(cudaEventDestroy(m_cudaTransferStart));
		m_cudaTransferStart = nullptr;
	}
	if (m_cudaTransferStop)
	{
		checkCudaErrors(cudaEventDestroy(m_cudaTransferStop));
		m_cudaTransferStop = nullptr;
	}
	if (m_hostData)
	{
		checkCudaErrors(cudaFreeHost(m_hostData));
		m_hostData = NULL;
	}
	if (m_window)
		CBenchmarkWindow::ReleaseTextures();

	if (m_pboIds)
	{
		glDeleteBuffers(theApp->m_bufferCount, m_pboIds);
		delete[] m_pboIds;
		m_pboIds = NULL;
	}

	if (m_deviceID >= 0)
		checkCudaErrors(cudaDeviceReset());
}

void CBenchmarkCUDA::Run()
{
	if (!m_window)
	{
		theApp->m_status = "The benchmark window is unavailable";
		return;
	}
	m_window->Initialise(Init);
	m_window->AddUpdateTexture(UpdateTexture);
	m_window->Run(CopyTextureCuda);
}

bool CBenchmarkCUDA::CopyTextureCuda()
{
	checkCudaErrors(cudaSetDevice(m_deviceID));
	return TestHostToDeviceTransfer();
}

bool CBenchmarkCUDA::InitPBOs()
{
	if (!GLEW_ARB_pixel_buffer_object)
	{
		std::cout << "PixelBuffersObjects not supported by graphicscard." << std::endl;
		return false;
	}

	const unsigned int numBuffers = theApp->m_bufferCount;

	if(!m_pboIds)
		m_pboIds = new GLuint[numBuffers];

	if(!m_cudaGraphicsResources)
		m_cudaGraphicsResources = new cudaGraphicsResource_t[numBuffers]();

	glGenBuffers(numBuffers, m_pboIds);

	for(int i = 0; i < theApp->m_numTextures; i++)
	{
		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_pboIds[i]);

		if (GLEW_VERSION_4_4)
		{
			if(PERSISTENT_TEXTURE)
				glBufferStorage(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT);
			else
				glBufferStorage(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_MAP_WRITE_BIT);
		}
		else
			glBufferData(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_DYNAMIC_DRAW);

		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

		SDK_CHECK_ERROR_GL();

		checkCudaErrors(cudaGraphicsGLRegisterBuffer(&m_cudaGraphicsResources[i], m_pboIds[i], cudaGraphicsRegisterFlagsWriteDiscard));
	}

	return true;
}

bool CBenchmarkCUDA::Init()
{
	if(!InitCUDA())
		return false;

	if(!InitPBOs())
		return false;

	if(!InitTextures())
		return false;

	return true;
}

bool CBenchmarkCUDA::InitTextures()
{
	m_window->m_textureIds = new GLuint[theApp->m_bufferCount];
	glGenTextures(theApp->m_bufferCount, m_window->m_textureIds);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	for (int id = 0; id < theApp->m_bufferCount; id++)
	{
		glBindTexture(GL_TEXTURE_2D, m_window->m_textureIds[id]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glTexImage2D(GL_TEXTURE_2D, 0, GetTextureInternalFormat(theApp->m_pixelFormat), theApp->m_imgWidth, theApp->m_imgHeight, 0, GetPixelTransferFormat(theApp->m_pixelFormat), GL_UNSIGNED_BYTE, NULL);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	
	SDK_CHECK_ERROR_GL();

	return true;
}

bool CBenchmarkCUDA::InitCUDA()
{
	unsigned int deviceCount = 0;
	int deviceID = 0;
	checkCudaErrors(cudaGLGetDevices(&deviceCount, &deviceID, 1, cudaGLDeviceListAll));
	if (deviceCount == 0)
	{
		std::fprintf(stderr, "No CUDA device is associated with the current OpenGL context.\n");
		return false;
	}

	m_deviceID = deviceID;
	checkCudaErrors(cudaSetDevice(m_deviceID));
	checkCudaErrors(cudaEventCreate(&m_cudaTransferStart));
	checkCudaErrors(cudaEventCreate(&m_cudaTransferStop));
	return true;
}

bool CBenchmarkCUDA::TestHostToDeviceTransfer()
{
	if (!m_hostData)
		return false;
	checkCudaErrors(cudaEventRecord(m_cudaTransferStart, 0));

	for(int i = 0; i < theApp->m_bufferCount; i++)
	{
		checkCudaErrors(cudaGraphicsMapResources(1, &m_cudaGraphicsResources[i]));

		unsigned char* deviceData = nullptr;
		size_t retSize = 0;
		checkCudaErrors(cudaGraphicsResourceGetMappedPointer(reinterpret_cast<void**>(&deviceData), &retSize, m_cudaGraphicsResources[i]));

		if(retSize != theApp->m_bufferSize)
			return false;

		checkCudaErrors(cudaMemcpyAsync(deviceData, m_hostData, theApp->m_bufferSize, cudaMemcpyHostToDevice, 0));

		checkCudaErrors(cudaGraphicsUnmapResources(1, &m_cudaGraphicsResources[i]));

		// OpenGL reads the CUDA-populated PBO into its texture after CUDA releases it.
		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_pboIds[i]);
		glBindTexture(GL_TEXTURE_2D, m_window->m_textureIds[i]);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, theApp->m_imgWidth, theApp->m_imgHeight, GetPixelTransferFormat(theApp->m_pixelFormat), GL_UNSIGNED_BYTE, NULL);
		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

		SDK_CHECK_ERROR_GL();
	}

	checkCudaErrors(cudaEventRecord(m_cudaTransferStop, 0));
	checkCudaErrors(cudaDeviceSynchronize());

	float elapsedMilliseconds = 0.0f;
	checkCudaErrors(cudaEventElapsedTime(&elapsedMilliseconds, m_cudaTransferStart, m_cudaTransferStop));
	CBenchmarkWindow::CalculateGpuUploadBps(static_cast<double>(elapsedMilliseconds) * 1000000.0);

	return true;
}

void CBenchmarkCUDA::UpdateTexture()
{
	if(LOAD_IMAGE_FROM_FILE)
	{
		if(m_textureInitedOnce)
			return;

		CImage *pImage = NULL;
		pImage = theApp->LoadSourceImage(theApp->m_imagePath);

		if(!pImage)
		{
			theApp->m_status = "Source image could not be loaded";
			return;
		}

		if(theApp->m_imgWidth != pImage->sizeX || theApp->m_imgHeight != pImage->sizeY)
		{
			theApp->m_status = "Source image dimensions do not match the workload";
			delete[] pImage->data;
			delete pImage;
			return;
		}

		const size_t imageSize = static_cast<size_t>(pImage->sizeX)
			* static_cast<size_t>(pImage->sizeY)
			* static_cast<size_t>(pImage->channels);
		if(imageSize != static_cast<size_t>(theApp->m_bufferSize))
		{
			theApp->m_status = "Source image format does not match the workload";
			delete[] pImage->data;
			delete pImage;
			return;
		}

		checkCudaErrors(cudaHostAlloc(reinterpret_cast<void**>(&m_hostData), theApp->m_bufferSize, cudaHostAllocDefault));

		memcpy(m_hostData, pImage->data, theApp->m_bufferSize);
		if (theApp->m_pixelFormat == GL_BGR || theApp->m_pixelFormat == GL_BGRA)
		{
			for (size_t pixel = 0; pixel < imageSize / pImage->channels; ++pixel)
				std::swap(m_hostData[pixel * pImage->channels], m_hostData[pixel * pImage->channels + 2]);
		}
		delete[] pImage->data;
		delete pImage;

		m_textureInitedOnce = true;

		return;
	}

	if (!m_hostData)
		checkCudaErrors(cudaHostAlloc(reinterpret_cast<void**>(&m_hostData), theApp->m_bufferSize, cudaHostAllocDefault));

	static int offset = 0;

	if(!theApp->m_randomizeTexture)
	{
		if(!m_textureInitedOnce || DYNAMIC_TEXTURES)
		{
			int position = 0;
			for (int idy = 0; idy < theApp->m_imgHeight; ++idy)
			{
				for (int idx = 0; idx < theApp->m_imgWidth; ++idx)
				{
					for (int idz = 0; idz < theApp->m_bytesWide; ++idz)
					{
						m_hostData[position++] = (unsigned char)((idx+offset) % 256);
					}
				}
			}

			offset++;
			if(offset > 255)
				offset = 0;

			m_textureInitedOnce = true;
		}
	}
	else
	{
		if(DYNAMIC_TEXTURES)
		{
			memset(m_hostData, rand()%100, theApp->m_bufferSize);
		}
		else
		{
			if(m_textureInitedOnce)
				return;

			srand(time(NULL));
			for (int i = 0; i < theApp->m_bufferSize; i++)
				m_hostData[i] = rand();

			m_textureInitedOnce = true;
		}
	}
}

