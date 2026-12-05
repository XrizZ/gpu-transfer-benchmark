#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <vector>
#include "HighPerformanceCounter.h"
#include "glew\include\GL\glew.h"

constexpr int COUNTERMAX = 100;

class CBenchmarkWindow
{
public:
	static GLuint* m_textureIds;
	static double m_transfer;
	static double m_gpuTransfer;
	static std::vector<double> m_gpuThroughputSamples;
	static std::vector<double> m_gpuLatencySamplesMs;
	static std::vector<double> m_endToEndLatencySamplesMs;
	static double m_fps;
	static float m_timeDelta;
	static CBenchmarkWindow* GetActiveWindow();
	static void ReleaseTextures();
	static void ResetMeasurements();
	static void SetSampleCollectionEnabled(bool enabled);
	static void CalculateGpuUploadBps(double elapsedNanoseconds);
	static void CalculateGpuUploadBps(double elapsedNanoseconds, double bytesPerBatch);

	CBenchmarkWindow();
	~CBenchmarkWindow();

	void Run();
	bool Initialise(bool(*initFunction)(void));
	void Run(bool(*runFunction)(void));
	void AddUpdateTexture(void(*updateFunction)(void));
	void ClearBenchmarkCallbacks();
	bool IsBenchmarkActive() const;

private:
	static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
	static void CalculateTimeAndBps(double elapsedMilliseconds);
	void RenderFrame();
	void RenderTextureBuffers();
	void RenderUI();
	bool CreateWindowAndContext();
	void DestroyWindowAndContext();

	static CBenchmarkWindow* s_activeWindow;
	static bool(*m_fpInit)(void);
	static bool(*m_fpRunBufferTest)(void);
	static void(*m_fpUpdateTexture)(void);
	static double m_timeCounter[COUNTERMAX];
	static double m_gpuTimeCounter[COUNTERMAX];
	static bool m_collectSamples;
	static int m_time;
	static int m_gpuTime;
	static double m_timeDif;
	static LARGE_INTEGER m_frameStart;
	static LARGE_INTEGER m_freq;
	static CHighPerformanceCounter timer;

	HWND m_hwnd;
	HDC m_deviceContext;
	HGLRC m_glContext;
	bool m_running;
	bool m_benchmarkActive;
	bool m_imguiContextCreated;
	bool m_imguiWin32Initialized;
	bool m_imguiOpenGLInitialized;
};