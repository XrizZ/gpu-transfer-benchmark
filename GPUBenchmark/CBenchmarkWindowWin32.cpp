#include "CBenchmarkWindowWin32.h"
#include "CMainAppWin32.h"
#include "third_party\imgui\imgui.h"
#include "third_party\imgui\backends\imgui_impl_win32.h"
#include "third_party\imgui\backends\imgui_impl_opengl3.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

CBenchmarkWindow* CBenchmarkWindow::s_activeWindow = nullptr;
GLuint* CBenchmarkWindow::m_textureIds = nullptr;
double CBenchmarkWindow::m_transfer = 0.0;
double CBenchmarkWindow::m_gpuTransfer = 0.0;
std::vector<double> CBenchmarkWindow::m_gpuThroughputSamples;
std::vector<double> CBenchmarkWindow::m_gpuLatencySamplesMs;
std::vector<double> CBenchmarkWindow::m_endToEndLatencySamplesMs;
float CBenchmarkWindow::m_timeDelta = 0.0f;
bool(*CBenchmarkWindow::m_fpInit)(void) = nullptr;
bool(*CBenchmarkWindow::m_fpRunBufferTest)(void) = nullptr;
void(*CBenchmarkWindow::m_fpUpdateTexture)(void) = nullptr;
double CBenchmarkWindow::m_timeCounter[COUNTERMAX] = {};
double CBenchmarkWindow::m_gpuTimeCounter[COUNTERMAX] = {};
bool CBenchmarkWindow::m_collectSamples = true;
int CBenchmarkWindow::m_time = 0;
int CBenchmarkWindow::m_gpuTime = 0;
double CBenchmarkWindow::m_timeDif = 0.0;
double CBenchmarkWindow::m_fps = 0.0;
LARGE_INTEGER CBenchmarkWindow::m_frameStart = {};
LARGE_INTEGER CBenchmarkWindow::m_freq = {};
CHighPerformanceCounter CBenchmarkWindow::timer;

CBenchmarkWindow::CBenchmarkWindow()
	: m_hwnd(nullptr), m_deviceContext(nullptr), m_glContext(nullptr), m_running(false), m_benchmarkActive(false), m_imguiContextCreated(false), m_imguiWin32Initialized(false), m_imguiOpenGLInitialized(false)
{
	s_activeWindow = this;
	m_time = 0;
	m_gpuTime = 0;
	m_transfer = 0.0;
	m_gpuTransfer = 0.0;
}

CBenchmarkWindow::~CBenchmarkWindow()
{
	if (theApp)
		theApp->StopBenchmark();
	DestroyWindowAndContext();
	if (s_activeWindow == this)
		s_activeWindow = nullptr;
}

CBenchmarkWindow* CBenchmarkWindow::GetActiveWindow()
{
	return s_activeWindow;
}

void CBenchmarkWindow::ReleaseTextures()
{
	if (m_textureIds)
	{
		glDeleteTextures(theApp->m_numTextures, m_textureIds);
		delete[] m_textureIds;
		m_textureIds = nullptr;
	}
}

void CBenchmarkWindow::ResetMeasurements()
{
	m_time = 0;
	m_gpuTime = 0;
	m_timeDif = 0.0;
	m_transfer = 0.0;
	m_gpuTransfer = 0.0;
	m_gpuThroughputSamples.clear();
	m_gpuLatencySamplesMs.clear();
	m_endToEndLatencySamplesMs.clear();
	m_collectSamples = true;
}

void CBenchmarkWindow::SetSampleCollectionEnabled(bool enabled)
{
	m_collectSamples = enabled;
}

bool CBenchmarkWindow::CreateWindowAndContext()
{
	WNDCLASSEXW windowClass = {};
	windowClass.cbSize = sizeof(windowClass);
	windowClass.style = CS_OWNDC;
	windowClass.lpfnWndProc = WindowProcedure;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
	windowClass.lpszClassName = L"GLCopyTestWindow";
	if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
		return false;

	const DWORD windowStyle = WS_OVERLAPPEDWINDOW | WS_SIZEBOX | WS_MAXIMIZEBOX;
	RECT bounds = { 0, 0, theApp->m_windowWidth, theApp->m_windowHeight };
	AdjustWindowRect(&bounds, windowStyle, FALSE);
	m_hwnd = CreateWindowExW(0, windowClass.lpszClassName, L"GPU Transfer Benchmark",
		windowStyle, CW_USEDEFAULT, CW_USEDEFAULT,
		bounds.right - bounds.left, bounds.bottom - bounds.top, nullptr, nullptr,
		windowClass.hInstance, this);
	if (!m_hwnd)
		return false;

	m_deviceContext = GetDC(m_hwnd);
	PIXELFORMATDESCRIPTOR pixelFormat = {};
	pixelFormat.nSize = sizeof(pixelFormat);
	pixelFormat.nVersion = 1;
	pixelFormat.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	pixelFormat.iPixelType = PFD_TYPE_RGBA;
	pixelFormat.cColorBits = 32;
	pixelFormat.cDepthBits = 24;
	pixelFormat.iLayerType = PFD_MAIN_PLANE;
	const int format = ChoosePixelFormat(m_deviceContext, &pixelFormat);
	if (!format || !SetPixelFormat(m_deviceContext, format, &pixelFormat))
		return false;

	m_glContext = wglCreateContext(m_deviceContext);
	if (!m_glContext || !wglMakeCurrent(m_deviceContext, m_glContext))
		return false;

	glewExperimental = GL_TRUE;
	if (glewInit() != GLEW_OK)
		return false;
	glGetError();

	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	m_imguiContextCreated = true;
	ImGui::StyleColorsDark();
	if (!ImGui_ImplWin32_InitForOpenGL(m_hwnd))
		return false;
	m_imguiWin32Initialized = true;
	if (!ImGui_ImplOpenGL3_Init())
		return false;
	m_imguiOpenGLInitialized = true;
	ShowWindow(m_hwnd, SW_SHOW);
	UpdateWindow(m_hwnd);
	QueryPerformanceFrequency(&m_freq);
	QueryPerformanceCounter(&m_frameStart);
	return true;
}

void CBenchmarkWindow::DestroyWindowAndContext()
{
	if (m_imguiOpenGLInitialized)
	{
		ImGui_ImplOpenGL3_Shutdown();
		m_imguiOpenGLInitialized = false;
	}
	if (m_imguiWin32Initialized)
	{
		ImGui_ImplWin32_Shutdown();
		m_imguiWin32Initialized = false;
	}
	if (m_imguiContextCreated)
	{
		ImGui::DestroyContext();
		m_imguiContextCreated = false;
	}
	if (m_glContext)
	{
		wglMakeCurrent(nullptr, nullptr);
		wglDeleteContext(m_glContext);
		m_glContext = nullptr;
	}
	if (m_deviceContext && m_hwnd)
	{
		ReleaseDC(m_hwnd, m_deviceContext);
		m_deviceContext = nullptr;
	}
	if (m_hwnd)
	{
		DestroyWindow(m_hwnd);
		m_hwnd = nullptr;
	}
}

void CBenchmarkWindow::Run()
{
	if (!CreateWindowAndContext())
	{
		MessageBoxW(nullptr, L"Could not initialize the OpenGL/ImGui window.", L"GLCopyTest", MB_OK | MB_ICONERROR);
		DestroyWindowAndContext();
		return;
	}

	m_running = true;
	while (m_running)
	{
		MSG message;
		while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE))
		{
			if (message.message == WM_QUIT)
				m_running = false;
			TranslateMessage(&message);
			DispatchMessage(&message);
		}
		if (m_running)
			RenderFrame();
	}
	if (theApp)
		theApp->StopBenchmark();
	DestroyWindowAndContext();
}

bool CBenchmarkWindow::Initialise(bool(*initFunction)(void))
{
	m_fpInit = initFunction;
	const std::string previousStatus = theApp->m_status;
	if (m_fpInit && m_fpInit())
	{
		m_benchmarkActive = true;
		theApp->m_status = "Benchmark initialized";
		return true;
	}
	m_fpInit = nullptr;
	m_benchmarkActive = false;
	if (theApp->m_status == previousStatus)
		theApp->m_status = "Benchmark initialization failed";
	return false;
}

void CBenchmarkWindow::Run(bool(*runFunction)(void))
{
	m_fpRunBufferTest = m_benchmarkActive ? runFunction : nullptr;
	if (theApp && m_benchmarkActive)
		theApp->m_status = "Running";
}

void CBenchmarkWindow::AddUpdateTexture(void(*updateFunction)(void))
{
	m_fpUpdateTexture = updateFunction;
}

void CBenchmarkWindow::ClearBenchmarkCallbacks()
{
	m_fpInit = nullptr;
	m_fpRunBufferTest = nullptr;
	m_fpUpdateTexture = nullptr;
	m_benchmarkActive = false;
}

bool CBenchmarkWindow::IsBenchmarkActive() const
{
	return m_benchmarkActive;
}

LRESULT CALLBACK CBenchmarkWindow::WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	CBenchmarkWindow* self = reinterpret_cast<CBenchmarkWindow*>(GetWindowLongPtr(window, GWLP_USERDATA));
	if (message == WM_NCCREATE)
	{
		const CREATESTRUCT* create = reinterpret_cast<const CREATESTRUCT*>(lParam);
		self = static_cast<CBenchmarkWindow*>(create->lpCreateParams);
		SetWindowLongPtr(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
	}
	if (self && self->m_imguiWin32Initialized && ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam))
		return 1;

	switch (message)
	{
	case WM_SIZE:
		if (wParam != SIZE_MINIMIZED && self)
		{
			theApp->m_windowWidth = LOWORD(lParam);
			theApp->m_windowHeight = HIWORD(lParam);
			if (self->m_glContext)
				glViewport(0, 0, theApp->m_windowWidth, theApp->m_windowHeight);
		}
		return 0;
	case WM_CLOSE:
		if (self)
			self->m_running = false;
		PostQuitMessage(0);
		return 0;
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProc(window, message, wParam, lParam);
}

void CBenchmarkWindow::RenderFrame()
{
	if (m_fpUpdateTexture && m_benchmarkActive)
		m_fpUpdateTexture();

	// Measure uploads before rendering, which would otherwise add unrelated GPU work.
	SetSampleCollectionEnabled(theApp->PrepareComparisonFrame());

	timer.Tick();
	const bool testSucceeded = m_fpRunBufferTest && m_fpRunBufferTest();
	m_timeDelta = static_cast<float>(timer.GetDeltaInMS());
	theApp->CompleteComparisonFrame(testSucceeded);
	if (testSucceeded)
		CalculateTimeAndBps(m_timeDelta);

	glViewport(0, 0, theApp->m_windowWidth, theApp->m_windowHeight);
	glClearColor(0.055f, 0.065f, 0.08f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	RenderTextureBuffers();

	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
	RenderUI();
	ImGui::Render();
	ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
	SwapBuffers(m_deviceContext);

	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	const double seconds = static_cast<double>(now.QuadPart - m_frameStart.QuadPart) / static_cast<double>(m_freq.QuadPart);
	if (seconds > 0.0)
		m_fps = 1.0 / seconds;
	m_frameStart = now;
}

void CBenchmarkWindow::RenderTextureBuffers()
{
	if (!m_textureIds || theApp->m_bufferCount <= 0)
		return;

	const int columns = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(theApp->m_bufferCount))));
	const int rows = (theApp->m_bufferCount + columns - 1) / columns;
	const float cellWidth = static_cast<float>(theApp->m_windowWidth) / columns;
	const float cellHeight = static_cast<float>(theApp->m_windowHeight) / rows;
	const float pad = std::max(2.0f, std::min(cellWidth, cellHeight) * 0.02f);

	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, theApp->m_windowWidth, theApp->m_windowHeight, 0, -1, 1);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glEnable(GL_TEXTURE_2D);
	glColor4f(1, 1, 1, 1);
	for (int i = 0; i < theApp->m_bufferCount; ++i)
	{
		float left = 0.0f, right = 1.0f, top = 1.0f, bottom = 0.0f;
		unsigned int textureIndex = 0;
		theApp->GetTextureCoordinatesByBufferID(i, left, right, top, bottom, textureIndex);
		if (textureIndex >= static_cast<unsigned int>(theApp->m_numTextures))
			continue;

		const float x = (i % columns) * cellWidth + pad;
		const float y = (i / columns) * cellHeight + pad;
		glBindTexture(GL_TEXTURE_2D, m_textureIds[textureIndex]);
		glBegin(GL_QUADS);
		glTexCoord2f(left, bottom); glVertex2f(x, y + cellHeight - pad);
		glTexCoord2f(right, bottom); glVertex2f(x + cellWidth - 2 * pad, y + cellHeight - pad);
		glTexCoord2f(right, top); glVertex2f(x + cellWidth - 2 * pad, y);
		glTexCoord2f(left, top); glVertex2f(x, y);
		glEnd();
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	glDisable(GL_TEXTURE_2D);
}

void CBenchmarkWindow::RenderUI()
{
	if (m_textureIds && theApp->m_bufferCount > 0)
	{
		const int columns = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(theApp->m_bufferCount))));
		const int rows = (theApp->m_bufferCount + columns - 1) / columns;
		const float cellWidth = static_cast<float>(theApp->m_windowWidth) / columns;
		const float cellHeight = static_cast<float>(theApp->m_windowHeight) / rows;
		const float pad = std::max(2.0f, std::min(cellWidth, cellHeight) * 0.02f);
		ImDrawList* background = ImGui::GetBackgroundDrawList();
		for (int i = 0; i < theApp->m_bufferCount; ++i)
		{
			char label[24];
			sprintf_s(label, "#%d", i);
			const ImVec2 textSize = ImGui::CalcTextSize(label);
			const float right = (i % columns + 1) * cellWidth - pad;
			const float bottom = (i / columns + 1) * cellHeight - pad;
			const ImVec2 textPosition(right - textSize.x - 6.0f, bottom - textSize.y - 4.0f);
			background->AddRectFilled(ImVec2(textPosition.x - 3.0f, textPosition.y - 2.0f),
				ImVec2(right, bottom), IM_COL32(0, 0, 0, 180), 3.0f);
			background->AddText(textPosition, IM_COL32(255, 255, 255, 255), label);
		}
	}
	theApp->DrawUI();
}

void CBenchmarkWindow::CalculateGpuUploadBps(double elapsedNanoseconds)
{
	CalculateGpuUploadBps(elapsedNanoseconds, static_cast<double>(theApp->m_bufferSize) * theApp->m_bufferCount);
}

void CBenchmarkWindow::CalculateGpuUploadBps(double elapsedNanoseconds, double bytesPerBatch)
{
	if (elapsedNanoseconds <= 0.0 || bytesPerBatch <= 0.0)
		return;

	if (m_collectSamples)
	{
		m_gpuThroughputSamples.push_back(bytesPerBatch / elapsedNanoseconds);
		m_gpuLatencySamplesMs.push_back(elapsedNanoseconds / 1000000.0);
	}
	m_gpuTimeCounter[m_gpuTime++] = elapsedNanoseconds;
	if (m_gpuTime == COUNTERMAX)
	{
		double total = 0.0;
		for (double sample : m_gpuTimeCounter)
			total += sample;
		m_gpuTransfer = bytesPerBatch / (total / COUNTERMAX);
		m_gpuTime = 0;
	}
}

void CBenchmarkWindow::CalculateTimeAndBps(double elapsedMilliseconds)
{
	if (m_collectSamples && elapsedMilliseconds > 0.0)
		m_endToEndLatencySamplesMs.push_back(elapsedMilliseconds);
	m_timeCounter[m_time++] = elapsedMilliseconds;
	if (m_time == COUNTERMAX)
	{
		double total = 0.0;
		for (double sample : m_timeCounter)
			total += sample;
		m_timeDif = total / COUNTERMAX;
		const double bytes = static_cast<double>(theApp->m_bufferSize) * theApp->m_bufferCount;
		m_transfer = bytes / (m_timeDif * 1000000.0);
		m_time = 0;
	}
}
