#include "CBenchmarkGL.h"
#pragma once
#include "CMainAppWin32.h"
#include <algorithm>
#include <iostream>
#include <time.h>

static const unsigned int WARMUP_ITERATIONS = 10;

CBenchmarkWindow* CBenchmarkGL::m_window;
unsigned char* CBenchmarkGL::m_pBuf;
GLuint* CBenchmarkGL::m_pboIds;
bool* CBenchmarkGL::m_currPBO;
bool CBenchmarkGL::m_textureInitedOnce;
GLubyte** CBenchmarkGL::m_gpuMemPtrArray;
GLuint* CBenchmarkGL::m_uploadPBOs;
GLuint CBenchmarkGL::m_gpuTimerQuery;
unsigned int CBenchmarkGL::m_warmupIterations;

CBenchmarkGL::CBenchmarkGL()
{
	m_window = CBenchmarkWindow::GetActiveWindow();
	m_pBuf = NULL;
	m_currPBO = NULL;
	m_textureInitedOnce = false;

	const int numPBOs = theApp->m_numTextures * (DUAL_BUFFERING ? 2 : 1);
	m_gpuMemPtrArray = new GLubyte*[numPBOs]();
	m_uploadPBOs = new GLuint[theApp->m_bufferCount];
	m_warmupIterations = 0;
	m_gpuTimerQuery = 0;
}


CBenchmarkGL::~CBenchmarkGL()
{
	const int numPBOs = theApp->m_numTextures * (DUAL_BUFFERING ? 2 : 1);
	if (m_gpuMemPtrArray && m_pboIds && GLEW_VERSION_4_5)
	{
		for (int i = 0; i < numPBOs; ++i)
		{
			if (m_gpuMemPtrArray[i])
				glUnmapNamedBuffer(m_pboIds[i]);
		}
	}

	if (m_gpuTimerQuery)
		glDeleteQueries(1, &m_gpuTimerQuery);

	if (m_pboIds)
	{
		glDeleteBuffers(numPBOs, m_pboIds);
		delete[] m_pboIds;
		m_pboIds = NULL;
	}

	if (DUAL_BUFFERING)
		delete[] m_currPBO;
	m_currPBO = NULL;

	if (m_window)
		CBenchmarkWindow::ReleaseTextures();
	delete[] m_pBuf;
	m_pBuf = NULL;

	if(m_gpuMemPtrArray)
		delete[] m_gpuMemPtrArray;
	m_gpuMemPtrArray = NULL;
	delete[] m_uploadPBOs;
	m_uploadPBOs = NULL;
}

void CBenchmarkGL::Run()
{
	if (!m_window)
	{
		theApp->m_status = "The benchmark window is unavailable";
		return;
	}
	m_window->Initialise(Init);
	m_window->AddUpdateTexture(UpdateTexture);
	m_window->Run(UploadTexturesFromPBOs);
}

bool CBenchmarkGL::UploadTexturesFromPBOs()
{
	if (!m_pBuf)
		return false;

	for (unsigned int i = 0; i < theApp->m_bufferCount; i++)
	{
		int pboOffset = 0;

		if(DUAL_BUFFERING)
		{
			if(m_currPBO[i])
				pboOffset = theApp->m_bufferCount;
		}

		GLubyte* ptr = NULL;
		if(GLEW_VERSION_4_5)
		{
			if(PERSISTENT_TEXTURE)
			{
				if(!m_gpuMemPtrArray[i + pboOffset])
					m_gpuMemPtrArray[i + pboOffset] = (GLubyte*)glMapNamedBufferRange(m_pboIds[i + pboOffset], 0, theApp->m_textureSize, GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
				ptr = m_gpuMemPtrArray[i + pboOffset];
			}
			else
				ptr = (GLubyte*)glMapNamedBufferRange(m_pboIds[i + pboOffset], 0, theApp->m_textureSize, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
		}
		else
		{
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, m_pboIds[i + pboOffset]);
			ptr = (GLubyte*)glMapBufferARB(GL_PIXEL_UNPACK_BUFFER_ARB, GL_WRITE_ONLY_ARB);
		}

		if (ptr)
		{
			memcpy(ptr, m_pBuf, theApp->m_bufferSize);

			if (!PERSISTENT_TEXTURE || !GLEW_VERSION_4_5)
			{
				if(GLEW_VERSION_4_5)
					glUnmapNamedBuffer(m_pboIds[i + pboOffset]);
				else
					glUnmapBufferARB(GL_PIXEL_UNPACK_BUFFER_ARB);
			}
		}
		else
		{
			return false;
		}

		m_uploadPBOs[i] = m_pboIds[i + pboOffset];
		if (DUAL_BUFFERING)
			m_currPBO[i] = !m_currPBO[i];
	}

	if (WITH_SYNC && m_gpuTimerQuery)
		glBeginQuery(GL_TIME_ELAPSED, m_gpuTimerQuery);

	for (unsigned int i = 0; i < theApp->m_bufferCount; i++)
	{
		if(GLEW_VERSION_4_5)
		{
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, m_uploadPBOs[i]);
			glTextureSubImage2D(m_window->m_textureIds[i], 0, 0, 0, theApp->m_imgWidth, theApp->m_imgHeight, GetPixelTransferFormat(theApp->m_pixelFormat), GL_UNSIGNED_BYTE, 0);
			glBindBufferARB(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
		}
		else
		{
			glBindTexture(GL_TEXTURE_2D, m_window->m_textureIds[i]);
			if (DUAL_BUFFERING)
				glBindBuffer(GL_PIXEL_UNPACK_BUFFER_ARB, m_uploadPBOs[i]);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, theApp->m_imgWidth, theApp->m_imgHeight, GetPixelTransferFormat(theApp->m_pixelFormat), GL_UNSIGNED_BYTE, 0);
			glBindBufferARB(GL_PIXEL_UNPACK_BUFFER_ARB, 0);
			glBindTexture(GL_TEXTURE_2D, 0);
		}
	}

	if (WITH_SYNC && m_gpuTimerQuery)
		glEndQuery(GL_TIME_ELAPSED);

	if (WITH_SYNC)
	{
		GLsync transferFence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		if (!transferFence)
			return false;

		GLenum waitResult = GL_TIMEOUT_EXPIRED;
		while (waitResult == GL_TIMEOUT_EXPIRED)
			waitResult = glClientWaitSync(transferFence, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000);
		glDeleteSync(transferFence);
		if (waitResult != GL_ALREADY_SIGNALED && waitResult != GL_CONDITION_SATISFIED)
			return false;
	}

	if (WITH_SYNC && m_gpuTimerQuery)
	{
		GLuint64 elapsedNanoseconds = 0;
		glGetQueryObjectui64v(m_gpuTimerQuery, GL_QUERY_RESULT, &elapsedNanoseconds);
		if (m_warmupIterations >= WARMUP_ITERATIONS)
			CBenchmarkWindow::CalculateGpuUploadBps(static_cast<double>(elapsedNanoseconds));
	}

	if (m_warmupIterations < WARMUP_ITERATIONS)
	{
		++m_warmupIterations;
		return false;
	}

	return true;
}

bool CBenchmarkGL::Init()
{
	if(!InitPBOs())
		return false;
	
	if(!InitTextures())
		return false;

	return true;
}

bool CBenchmarkGL::InitPBOs()
{
	if(!GLEW_ARB_pixel_buffer_object)
	{
		std::cout << "PixelBuffersObjects not supported by graphicscard." << std::endl;
		return false;
	}

	int numPBOs = theApp->m_numTextures + DUAL_BUFFERING*theApp->m_numTextures;

	if(!m_pboIds)
		m_pboIds = new GLuint[numPBOs];

	glGenBuffers(numPBOs, m_pboIds);

	if(DUAL_BUFFERING)
	{
		m_currPBO = new bool[theApp->m_numTextures];
		for(unsigned int i=0; i<theApp->m_numTextures; i++)
			m_currPBO[i] = false;
	}

	for(int i = 0; i < theApp->m_numTextures; i++)
	{
		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_pboIds[i]);

		if (GLEW_VERSION_4_4)
		{
			if(PERSISTENT_TEXTURE)
				glBufferStorage(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
			else
				glBufferStorage(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_MAP_WRITE_BIT);
		}
		else
			glBufferData(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_STREAM_DRAW);

		if(DUAL_BUFFERING)
		{
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_pboIds[i + theApp->m_numTextures]);

			if (GLEW_VERSION_4_4)
			{
				if(PERSISTENT_TEXTURE)
					glBufferStorage(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
				else
					glBufferStorage(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_MAP_WRITE_BIT);
			}
			else
				glBufferData(GL_PIXEL_UNPACK_BUFFER, theApp->m_textureSize, 0, GL_STREAM_DRAW);
		}

	}
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

	if (GLEW_VERSION_3_3)
		glGenQueries(1, &m_gpuTimerQuery);

	return true;
}

bool CBenchmarkGL::InitTextures()
{
	m_window->m_textureIds = new GLuint[theApp->m_numTextures];
	glGenTextures(theApp->m_numTextures, m_window->m_textureIds);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	for (int i = 0; i < theApp->m_numTextures; i++)
	{
		glBindTexture(GL_TEXTURE_2D, m_window->m_textureIds[i]);

		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		glTexImage2D(GL_TEXTURE_2D, 0, GetTextureInternalFormat(theApp->m_pixelFormat), theApp->m_textureWidth, theApp->m_textureHeight, 0, GetPixelTransferFormat(theApp->m_pixelFormat), GL_UNSIGNED_BYTE, NULL);

		glBindTexture(GL_TEXTURE_2D, 0);
	}
	return true;
}

void CBenchmarkGL::UpdateTexture()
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

		m_pBuf = new unsigned char[theApp->m_bufferSize];

		memcpy(m_pBuf, pImage->data, theApp->m_bufferSize);
		if (theApp->m_pixelFormat == GL_BGR || theApp->m_pixelFormat == GL_BGRA)
		{
			for (size_t pixel = 0; pixel < imageSize / pImage->channels; ++pixel)
				std::swap(m_pBuf[pixel * pImage->channels], m_pBuf[pixel * pImage->channels + 2]);
		}
		delete[] pImage->data;
		delete pImage;

		m_textureInitedOnce = true;

		return;
	}

	if(!m_pBuf)
		m_pBuf = new unsigned char[theApp->m_bufferSize];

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
						m_pBuf[position++] = (unsigned char)((idx+offset) % 256);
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
			memset(m_pBuf, rand()%100, theApp->m_bufferSize);
		}
		else
		{
			if(m_textureInitedOnce)
				return;

			srand(time(NULL));
			for (int i = 0; i < theApp->m_bufferSize; i++)
				m_pBuf[i] = rand();

			m_textureInitedOnce = true;
		}
	}
}

