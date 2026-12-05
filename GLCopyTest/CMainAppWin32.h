#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "glew\include\GL\glew.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

constexpr int MAX_TEXTURE_SIZE = 16384;
constexpr int TGA_RGB = 2;
constexpr int TGA_A = 3;
constexpr int TGA_RLE = 10;

class CBenchmarkGL;
class CBenchmarkCUDA;
class CBenchmarkVulkan;
struct PcieLinkMonitor;

struct CImage
{
	int channels;
	int sizeX;
	int sizeY;
	unsigned char* data;
};

struct BackendComparisonResult
{
	std::string backend;
	std::string status = "Pending";
	std::string details;
	std::string timingScope;
	unsigned int sampleCount = 0;
	uint64_t bytesPerBatch = 0;
	double gpuThroughputMedian = 0.0;
	double gpuThroughputMean = 0.0;
	double gpuThroughputStdDev = 0.0;
	double gpuLatencyMedianMs = 0.0;
	double gpuLatencyMeanMs = 0.0;
	double endToEndLatencyMedianMs = 0.0;
	double endToEndLatencyMeanMs = 0.0;
};

inline GLenum GetPixelTransferFormat(GLenum pixelFormat)
{
	switch (pixelFormat)
	{
		case GL_BGR: return GL_BGR;
		case GL_BGRA: return GL_BGRA;
		case GL_RGBA: return GL_RGBA;
		default: return GL_RGB;
	}
}

inline GLint GetTextureInternalFormat(GLenum pixelFormat)
{
	return pixelFormat == GL_RGBA || pixelFormat == GL_BGRA
		? GL_RGBA8
		: GL_RGB8;
}

class CMainApp
{
public:
	CMainApp();
	~CMainApp();

	void StartMenu();
	void DrawUI();
	void RunGLTest();
	void RunCUDATest();
	void RunVulkanTest();
	void StopBenchmark();
	void StartAllBenchmarks();
	void UpdateComparisonRun();
	void DrawComparisonWindow();
	bool SaveComparisonCsv();
	bool IsComparisonActive() const;
	bool PrepareComparisonFrame();
	void CompleteComparisonFrame(bool successful);
	bool GetTextureCoordinatesByBufferID(unsigned int bufferIndex, float& left, float& right, float& top, float& bottom, unsigned int& textureID);
	CImage* LoadSourceImage(const std::wstring& fileName);
	CImage* LoadTGA(const std::wstring& fileName);
	void SetSize();
	void CalcTextureDimensions();

	bool m_randomizeTexture = false;
	bool m_dynamicTextures = true;
	bool m_loadImageFromFile = true;
	int m_selectedBackend = 0;
	int m_bytesWide = 3;
	int m_imgWidth = 1920;
	int m_imgHeight = 1080;
	int m_bufferCount = 32;
	int m_windowWidth = 1440;
	int m_windowHeight = 900;
	int m_textureWidth = 0;
	int m_textureHeight = 0;
	int m_textureSize = 0;
	int m_numTextures = 0;
	GLenum m_pixelFormat = GL_RGB;
	int m_bufferSize = 0;
	std::wstring m_imagePath = L"testImage.tga";
	std::string m_status = "Ready";

private:
	void StartComparisonStage();
	void ReleaseBenchmarkResources();

	CBenchmarkGL* m_glBenchmark = nullptr;
	CBenchmarkCUDA* m_cudaBenchmark = nullptr;
	CBenchmarkVulkan* m_vulkanBenchmark = nullptr;
	std::unique_ptr<PcieLinkMonitor> m_pcieLinkMonitor;
	std::vector<BackendComparisonResult> m_comparisonResults;
	bool m_comparisonActive = false;
	bool m_comparisonWindowOpen = false;
	unsigned int m_comparisonStage = 0;
	unsigned int m_comparisonWarmupRemaining = 0;
	unsigned int m_comparisonStageFrames = 0;
	unsigned int m_comparisonPcieGeneration = 0;
	unsigned int m_comparisonPcieWidth = 0;
	std::string m_comparisonRenderer;
	std::string m_comparisonSource;
	int m_comparisonWidth = 0;
	int m_comparisonHeight = 0;
	int m_comparisonBufferCount = 0;
	int m_comparisonBytesPerPixel = 0;
};

extern CMainApp* theApp;

#define DUAL_BUFFERING true
#define DYNAMIC_TEXTURES (theApp->IsComparisonActive() ? false : theApp->m_dynamicTextures)
#define LOAD_IMAGE_FROM_FILE (theApp->m_loadImageFromFile)
#define PERSISTENT_TEXTURE true
#define WITH_SYNC true
