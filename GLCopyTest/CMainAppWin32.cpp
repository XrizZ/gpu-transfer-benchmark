#include "CMainAppWin32.h"
#include "CBenchmarkGL.h"
#include "CBenchmarkCUDA.h"
#include "CBenchmarkVulkan.h"
#include "CBenchmarkWindowWin32.h"
#include "third_party\imgui\imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <shobjidl.h>
#include <wincodec.h>
#include <cwctype>
#pragma comment(lib, "windowscodecs.lib")

CMainApp* theApp = nullptr;

struct PcieLinkMonitor
{
	using NvmlInit = int(__cdecl*)();
	using NvmlShutdown = int(__cdecl*)();
	using NvmlGetHandleByIndex = int(__cdecl*)(unsigned int, void**);
	using NvmlGetCurrentLinkValue = int(__cdecl*)(void*, unsigned int*);

	HMODULE library = nullptr;
	NvmlShutdown shutdown = nullptr;
	NvmlGetCurrentLinkValue getCurrentGeneration = nullptr;
	NvmlGetCurrentLinkValue getCurrentWidth = nullptr;
	void* device = nullptr;
	bool initialized = false;
	unsigned int generation = 0;
	unsigned int width = 0;
	std::string status = "NVML is unavailable";

	PcieLinkMonitor()
	{
		library = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (!library)
		{
			status = "NVML unavailable (Windows error " + std::to_string(GetLastError()) + ")";
			return;
		}

		const auto init = reinterpret_cast<NvmlInit>(GetProcAddress(library, "nvmlInit_v2"));
		shutdown = reinterpret_cast<NvmlShutdown>(GetProcAddress(library, "nvmlShutdown"));
		const auto getHandle = reinterpret_cast<NvmlGetHandleByIndex>(GetProcAddress(library, "nvmlDeviceGetHandleByIndex_v2"));
		getCurrentGeneration = reinterpret_cast<NvmlGetCurrentLinkValue>(GetProcAddress(library, "nvmlDeviceGetCurrPcieLinkGeneration"));
		getCurrentWidth = reinterpret_cast<NvmlGetCurrentLinkValue>(GetProcAddress(library, "nvmlDeviceGetCurrPcieLinkWidth"));
		if (!init || !shutdown || !getHandle || !getCurrentGeneration || !getCurrentWidth)
		{
			status = "NVML PCIe query functions are unavailable";
			return;
		}

		const int result = init();
		if (result != 0)
		{
			status = "NVML initialization failed (code " + std::to_string(result) + ")";
			return;
		}
		initialized = true;

		const int handleResult = getHandle(0, &device);
		if (handleResult != 0)
			status = "NVIDIA GPU 0 unavailable through NVML (code " + std::to_string(handleResult) + ")";
		else
			Refresh();
	}

	~PcieLinkMonitor()
	{
		if (initialized && shutdown)
			shutdown();
		if (library)
			FreeLibrary(library);
	}

	void Refresh()
	{
		generation = 0;
		width = 0;
		if (!device)
			return;

		const int generationResult = getCurrentGeneration(device, &generation);
		const int widthResult = getCurrentWidth(device, &width);
		if (generationResult != 0 || widthResult != 0)
		{
			generation = 0;
			width = 0;
			status = "NVML PCIe link query failed (code " + std::to_string(generationResult != 0 ? generationResult : widthResult) + ")";
			return;
		}
		status = generation == 0 || width == 0 ? "PCIe link is idle or unavailable" : "Available";
	}
};

namespace
{
bool BrowseForTextureFile(std::wstring& selectedPath, std::string& error)
{
	const HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const bool uninitializeCom = SUCCEEDED(initResult);
	if (FAILED(initResult) && initResult != RPC_E_CHANGED_MODE)
	{
		error = "Could not initialize the file dialog (HRESULT " + std::to_string(static_cast<unsigned long>(initResult)) + ")";
		return false;
	}

	IFileOpenDialog* dialog = nullptr;
	HRESULT result = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
	if (SUCCEEDED(result))
	{
		const COMDLG_FILTERSPEC filters[] = {
			{ L"Images (*.tga;*.png;*.jpg;*.jpeg)", L"*.tga;*.png;*.jpg;*.jpeg" },
			{ L"Targa images (*.tga)", L"*.tga" },
			{ L"PNG images (*.png)", L"*.png" },
			{ L"JPEG images (*.jpg;*.jpeg)", L"*.jpg;*.jpeg" },
			{ L"All files (*.*)", L"*.*" }
		};
		result = dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
		if (SUCCEEDED(result))
			result = dialog->SetDefaultExtension(L"tga");
		DWORD options = 0;
		if (SUCCEEDED(result))
			result = dialog->GetOptions(&options);
		if (SUCCEEDED(result))
			result = dialog->SetOptions(options | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
		if (SUCCEEDED(result))
			result = dialog->Show(nullptr);
		if (SUCCEEDED(result))
		{
			IShellItem* item = nullptr;
			result = dialog->GetResult(&item);
			if (SUCCEEDED(result))
			{
				PWSTR path = nullptr;
				result = item->GetDisplayName(SIGDN_FILESYSPATH, &path);
				if (SUCCEEDED(result))
				{
					selectedPath = path;
					CoTaskMemFree(path);
				}
				item->Release();
			}
		}
		dialog->Release();
	}

	if (uninitializeCom)
		CoUninitialize();
	if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED))
		return false;
	if (FAILED(result))
		error = "Could not select the texture file (HRESULT " + std::to_string(static_cast<unsigned long>(result)) + ")";
	return SUCCEEDED(result);
}

std::string PathToUtf8(const std::wstring& path)
{
	if (path.empty())
		return {};
	const int pathLength = static_cast<int>(path.size());
	const int utf8Length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.c_str(), pathLength, nullptr, 0, nullptr, nullptr);
	if (utf8Length <= 0)
		return {};
	std::string utf8Path(static_cast<size_t>(utf8Length), '\0');
	if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.c_str(), pathLength, &utf8Path[0], utf8Length, nullptr, nullptr) != utf8Length)
		return {};
	return utf8Path;
}

double GetPcieTheoreticalBandwidth(unsigned int generation, unsigned int width)
{
	static constexpr double bandwidthPerLane[] = {
		0.0, 0.25, 0.5, 0.984625, 1.96925, 3.9384375, 7.5625, 15.125, 30.25
	};
	if (generation > 8 || width == 0)
		return 0.0;
	return bandwidthPerLane[generation] * width;
}

double GetMean(const std::vector<double>& values)
{
	if (values.empty())
		return 0.0;
	double total = 0.0;
	for (double value : values)
		total += value;
	return total / values.size();
}

double GetMedian(std::vector<double> values)
{
	if (values.empty())
		return 0.0;
	std::sort(values.begin(), values.end());
	const size_t middle = values.size() / 2;
	return values.size() % 2 == 0 ? (values[middle - 1] + values[middle]) / 2.0 : values[middle];
}

double GetStandardDeviation(const std::vector<double>& values)
{
	if (values.size() < 2)
		return 0.0;
	const double mean = GetMean(values);
	double squaredDifferences = 0.0;
	for (double value : values)
	{
		const double difference = value - mean;
		squaredDifferences += difference * difference;
	}
	return std::sqrt(squaredDifferences / values.size());
}

bool SelectCsvPath(std::wstring& path, std::string& error)
{
	const HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const bool uninitializeCom = SUCCEEDED(initResult);
	if (FAILED(initResult) && initResult != RPC_E_CHANGED_MODE)
	{
		error = "Could not initialize the CSV save dialog (HRESULT " + std::to_string(static_cast<unsigned long>(initResult)) + ")";
		return false;
	}

	IFileSaveDialog* dialog = nullptr;
	HRESULT result = CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
	if (SUCCEEDED(result))
	{
		const COMDLG_FILTERSPEC filter = { L"CSV files (*.csv)", L"*.csv" };
		result = dialog->SetFileTypes(1, &filter);
		if (SUCCEEDED(result))
			result = dialog->SetDefaultExtension(L"csv");
		if (SUCCEEDED(result))
			result = dialog->SetFileName(L"GPU-transfer-comparison.csv");
		if (SUCCEEDED(result))
			result = dialog->Show(nullptr);
		if (SUCCEEDED(result))
		{
			IShellItem* item = nullptr;
			result = dialog->GetResult(&item);
			if (SUCCEEDED(result))
			{
				PWSTR selectedPath = nullptr;
				result = item->GetDisplayName(SIGDN_FILESYSPATH, &selectedPath);
				if (SUCCEEDED(result))
				{
					path = selectedPath;
					CoTaskMemFree(selectedPath);
				}
				item->Release();
			}
		}
		dialog->Release();
	}

	if (uninitializeCom)
		CoUninitialize();
	if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED))
		return false;
	if (FAILED(result))
		error = "Could not select the CSV destination (HRESULT " + std::to_string(static_cast<unsigned long>(result)) + ")";
	return SUCCEEDED(result);
}

bool WriteCsvField(FILE* file, const std::string& value)
{
	if (std::fputc('"', file) == EOF)
		return false;
	for (char character : value)
	{
		if (character == '"' && std::fputc('"', file) == EOF)
			return false;
		if (std::fputc(character, file) == EOF)
			return false;
	}
	return std::fputc('"', file) != EOF;
}
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	CMainApp app;
	theApp = &app;
	app.StartMenu();
	theApp = nullptr;
	return 0;
}

CMainApp::CMainApp()
{
	m_pcieLinkMonitor = std::make_unique<PcieLinkMonitor>();
	std::unique_ptr<CImage> defaultImage(LoadSourceImage(m_imagePath));
	if (defaultImage && defaultImage->sizeX <= MAX_TEXTURE_SIZE && defaultImage->sizeY <= MAX_TEXTURE_SIZE)
	{
		m_imgWidth = defaultImage->sizeX;
		m_imgHeight = defaultImage->sizeY;
		m_bytesWide = defaultImage->channels;
		m_pixelFormat = defaultImage->channels == 4 ? GL_RGBA : GL_RGB;
		delete[] defaultImage->data;
	}
	else if (defaultImage)
	{
		delete[] defaultImage->data;
		m_status = "Default image dimensions exceed the supported texture size";
	}
	else
		m_status = "Default image testImage.tga could not be loaded";
	CalcTextureDimensions();
}

CMainApp::~CMainApp()
{
	StopBenchmark();
}

void CMainApp::StartMenu()
{
	CBenchmarkWindow window;
	window.Run();
}

void CMainApp::DrawUI()
{
	ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(ImVec2(340.0f, 0.0f), ImVec2(480.0f, static_cast<float>(std::max(300, m_windowHeight - 24))));
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.07f, 0.09f, 0.90f));
	ImGui::Begin("Benchmark", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_AlwaysAutoResize);
	UpdateComparisonRun();
	const ImGuiViewport* viewport = ImGui::GetMainViewport();
	const ImVec2 windowPos = ImGui::GetWindowPos();
	const ImVec2 windowSize = ImGui::GetWindowSize();
	const float minX = viewport->WorkPos.x;
	const float minY = viewport->WorkPos.y;
	const float maxX = std::max(minX, viewport->WorkPos.x + viewport->WorkSize.x - windowSize.x);
	const float maxY = std::max(minY, viewport->WorkPos.y + viewport->WorkSize.y - windowSize.y);
	ImGui::SetWindowPos(ImVec2(std::min(std::max(windowPos.x, minX), maxX), std::min(std::max(windowPos.y, minY), maxY)), ImGuiCond_Always);

	const bool running = m_glBenchmark != nullptr || m_cudaBenchmark != nullptr || m_vulkanBenchmark != nullptr;
	if (!running && ImGui::Button("Run All", ImVec2(-1.0f, 32.0f)))
		StartAllBenchmarks();
	ImGui::BeginDisabled(running);
	ImGui::RadioButton("OpenGL", &m_selectedBackend, 0);
	ImGui::SameLine();
	ImGui::RadioButton("CUDA", &m_selectedBackend, 2);
	ImGui::SameLine();
	ImGui::RadioButton("Vulkan", &m_selectedBackend, 1);
	ImGui::EndDisabled();

	ImGui::Spacing();
	ImGui::TextUnformatted("Source Data");
	if (m_selectedBackend == 1)
		ImGui::TextWrapped("Vulkan uploads are not displayed because this window and its UI are rendered with OpenGL.");
	ImGui::Separator();
	bool settingsChanged = false;
	ImGui::BeginDisabled(running);
	if (ImGui::RadioButton("File", m_loadImageFromFile))
		m_loadImageFromFile = true;
	ImGui::SameLine();
	if (ImGui::RadioButton("Procedural texture", !m_loadImageFromFile))
		m_loadImageFromFile = false;
	if (m_loadImageFromFile)
	{
		if (ImGui::Button("Browse for image..."))
		{
			std::wstring selectedPath;
			std::string dialogError;
			if (BrowseForTextureFile(selectedPath, dialogError))
			{
				std::unique_ptr<CImage> image(LoadSourceImage(selectedPath));
				if (!image)
					m_status = "Selected image could not be loaded (supported: TGA, PNG, JPEG)";
				else if (image->sizeX > MAX_TEXTURE_SIZE || image->sizeY > MAX_TEXTURE_SIZE)
				{
					delete[] image->data;
					m_status = "Selected image dimensions exceed the supported texture size";
				}
				else
				{
					m_imagePath = selectedPath;
					m_imgWidth = image->sizeX;
					m_imgHeight = image->sizeY;
					m_bytesWide = image->channels;
					m_pixelFormat = image->channels == 4 ? GL_RGBA : GL_RGB;
					delete[] image->data;
					CalcTextureDimensions();
					m_status = "Source texture selected";
				}
			}
			else if (!dialogError.empty())
				m_status = dialogError;
		}
		const std::string displayPath = PathToUtf8(m_imagePath);
		ImGui::TextWrapped("Source: %s", displayPath.empty() ? "(path unavailable)" : displayPath.c_str());
		ImGui::Text("Dimensions: %d x %d", m_imgWidth, m_imgHeight);
		ImGui::Text("Pixel format: %s", m_bytesWide == 4 ? "RGBA" : "RGB");
	}
	else
	{
		settingsChanged |= ImGui::InputInt("Width", &m_imgWidth, 16, 128);
		settingsChanged |= ImGui::InputInt("Height", &m_imgHeight, 16, 128);
		ImGui::Checkbox("Randomize source data", &m_randomizeTexture);
		if (m_selectedBackend != 1)
		{
			ImGui::Checkbox("Regenerate data each batch", &m_dynamicTextures);
			ImGui::TextWrapped("Regeneration adds host-side work; disabled means the same procedural data is reused.");
		}
	}
	settingsChanged |= ImGui::InputInt("Buffers", &m_bufferCount, 1, 8);
	if (!m_loadImageFromFile)
	{
		const char* pixelFormats[] = { "RGB", "BGR", "RGB8", "RGBA", "BGRA" };
		int formatIndex = 0;
		switch (m_pixelFormat)
		{
		case GL_BGR: formatIndex = 1; break;
		case GL_RGB8: formatIndex = 2; break;
		case GL_RGBA: formatIndex = 3; break;
		case GL_BGRA: formatIndex = 4; break;
		default: break;
		}
		if (ImGui::Combo("Pixel format", &formatIndex, pixelFormats, IM_ARRAYSIZE(pixelFormats)))
		{
			static const GLenum formats[] = { GL_RGB, GL_BGR, GL_RGB8, GL_RGBA, GL_BGRA };
			m_pixelFormat = formats[formatIndex];
			m_bytesWide = formatIndex < 3 ? 3 : 4;
			settingsChanged = true;
		}
	}
	ImGui::EndDisabled();

	if (settingsChanged)
	{
		m_imgWidth = std::min(std::max(m_imgWidth, 1), MAX_TEXTURE_SIZE);
		m_imgHeight = std::min(std::max(m_imgHeight, 1), MAX_TEXTURE_SIZE);
		m_bufferCount = std::min(std::max(m_bufferCount, 1), 4096);
		CalcTextureDimensions();
		m_status = "Source data updated";
	}

	ImGui::Spacing();
	if (!running)
	{
		if (ImGui::Button("Run selected benchmark", ImVec2(-1.0f, 32.0f)))
		{
			if (m_selectedBackend == 0)
				RunGLTest();
			else if (m_selectedBackend == 1)
				RunVulkanTest();
			else
				RunCUDATest();
		}
	}
	else if (ImGui::Button("Stop benchmark", ImVec2(-1.0f, 32.0f)))
	{
		StopBenchmark();
	}
	if (!m_comparisonResults.empty() && !m_comparisonWindowOpen
		&& ImGui::Button("Show comparison report", ImVec2(-1.0f, 28.0f)))
		m_comparisonWindowOpen = true;

	ImGui::Spacing();
	ImGui::TextUnformatted("Results");
	ImGui::Separator();
	ImGui::TextDisabled("%s", m_status.c_str());

	m_pcieLinkMonitor->Refresh();
	const bool hasPcieLink = m_pcieLinkMonitor->generation != 0 && m_pcieLinkMonitor->width != 0;
	const double theoreticalBandwidth = hasPcieLink
		? GetPcieTheoreticalBandwidth(m_pcieLinkMonitor->generation, m_pcieLinkMonitor->width)
		: 0.0;
	const bool pcieUtilizationAvailable = m_selectedBackend != 1;
	const double actualBandwidthUsed = pcieUtilizationAvailable && theoreticalBandwidth > 0.0 && CBenchmarkWindow::m_gpuTransfer > 0.0
		? 100.0 * CBenchmarkWindow::m_gpuTransfer / theoreticalBandwidth
		: 0.0;

	ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
	if (ImGui::BeginChild("PrimaryResult", ImVec2(0.0f, 76.0f), ImGuiChildFlags_Borders))
	{
		ImGui::TextDisabled(m_selectedBackend == 1 ? "Vulkan GPU copy throughput" : "GPU upload throughput");
		ImGui::SetWindowFontScale(1.35f);
		ImGui::TextColored(ImVec4(0.35f, 0.78f, 1.0f, 1.0f), "%.3f GB/s", CBenchmarkWindow::m_gpuTransfer);
		ImGui::SetWindowFontScale(1.0f);
	}
	ImGui::EndChild();
	ImGui::PopStyleColor();

	if (m_comparisonActive)
		ImGui::TextDisabled("Backend comparison running; see the comparison report for backend-specific throughput.");
	else if (m_selectedBackend == 1)
		ImGui::TextWrapped("Vulkan reports GPU-timed buffer-to-image copy throughput; this is not a direct PCIe bandwidth measurement, so link utilization is unavailable.");
	else if (hasPcieLink && theoreticalBandwidth > 0.0 && CBenchmarkWindow::m_gpuTransfer > 0.0)
	{
		char utilizationLabel[64];
		sprintf_s(utilizationLabel, "Actual bandwidth used: %.1f%%", actualBandwidthUsed);
		const double barFraction = std::max(0.0, std::min(actualBandwidthUsed / 100.0, 1.0));
		ImGui::ProgressBar(static_cast<float>(barFraction), ImVec2(-1.0f, 18.0f), utilizationLabel);
	}
	else
		ImGui::TextDisabled("PCIe utilization appears after link detection and the first upload measurement.");

	if (ImGui::BeginTable("SecondaryResults", 2, ImGuiTableFlags_SizingStretchSame))
	{
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextDisabled("End-to-end");
		ImGui::Text("%.3f GB/s", CBenchmarkWindow::m_transfer);
		ImGui::TableNextColumn();
		ImGui::TextDisabled("Frame rate");
		ImGui::Text("%.1f FPS", CBenchmarkWindow::m_fps);
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::TextDisabled("Batch size");
		ImGui::Text("%.2f MB", static_cast<double>(m_bufferSize) * m_bufferCount / 1000000.0);
		ImGui::TableNextColumn();
		ImGui::TextDisabled("PCIe link");
		if (hasPcieLink)
			ImGui::Text("Gen %u | x%u", m_pcieLinkMonitor->generation, m_pcieLinkMonitor->width);
		else
			ImGui::TextUnformatted("Unavailable");
		ImGui::EndTable();
	}

	if (ImGui::CollapsingHeader("PCIe details"))
	{
		if (hasPcieLink)
			ImGui::Text("Theoretical one-way bandwidth: %.3f GB/s", theoreticalBandwidth);
		else
			ImGui::TextWrapped("NVIDIA GPU 0: %s", m_pcieLinkMonitor->status.c_str());
		ImGui::TextLinkOpenURL("PCI Express link performance table (Wikipedia)", "https://en.wikipedia.org/wiki/PCI_Express#Comparison_table");
	}

	ImGui::TextDisabled("End-to-end includes preparation and completion.");
	ImGui::End();
	ImGui::PopStyleColor();
	DrawComparisonWindow();
}

void CMainApp::RunGLTest()
{
	if (m_glBenchmark || m_cudaBenchmark || m_vulkanBenchmark)
		return;
	CBenchmarkWindow::ResetMeasurements();
	m_status = "Initializing OpenGL benchmark";
	m_glBenchmark = new CBenchmarkGL();
	m_glBenchmark->Run();
}

void CMainApp::RunCUDATest()
{
	if (m_glBenchmark || m_cudaBenchmark || m_vulkanBenchmark)
		return;
	CBenchmarkWindow::ResetMeasurements();
	m_status = "Initializing CUDA benchmark";
	m_cudaBenchmark = new CBenchmarkCUDA();
	m_cudaBenchmark->Run();
}

void CMainApp::RunVulkanTest()
{
	if (m_glBenchmark || m_cudaBenchmark || m_vulkanBenchmark)
		return;
	CBenchmarkWindow::ResetMeasurements();
	m_status = "Initializing Vulkan texture upload benchmark";
	m_vulkanBenchmark = new CBenchmarkVulkan();
	m_vulkanBenchmark->Run();
}

void CMainApp::StartAllBenchmarks()
{
	if (m_glBenchmark || m_cudaBenchmark || m_vulkanBenchmark)
		return;

	m_comparisonResults.clear();
	BackendComparisonResult openGLResult;
	openGLResult.backend = "OpenGL";
	openGLResult.timingScope = "GL_TIME_ELAPSED: texture upload commands";
	m_comparisonResults.push_back(openGLResult);
	BackendComparisonResult vulkanResult;
	vulkanResult.backend = "Vulkan";
	vulkanResult.timingScope = "Vulkan timestamps: RGBA staging buffer-to-image copies";
	m_comparisonResults.push_back(vulkanResult);
	BackendComparisonResult cudaResult;
	cudaResult.backend = "CUDA";
	cudaResult.timingScope = "CUDA events: H2D copies to interop PBOs";
	m_comparisonResults.push_back(cudaResult);
	m_comparisonActive = true;
	m_comparisonWindowOpen = true;
	m_comparisonStage = 0;
	m_comparisonPcieGeneration = 0;
	m_comparisonPcieWidth = 0;
	const GLubyte* renderer = glGetString(GL_RENDERER);
	m_comparisonRenderer = renderer ? reinterpret_cast<const char*>(renderer) : "Unavailable";
	m_comparisonSource = m_loadImageFromFile ? PathToUtf8(m_imagePath)
		: (m_randomizeTexture ? "Procedural (randomized, fixed during comparison)" : "Procedural (fixed during comparison)");
	m_comparisonWidth = m_imgWidth;
	m_comparisonHeight = m_imgHeight;
	m_comparisonBufferCount = m_bufferCount;
	m_comparisonBytesPerPixel = m_bytesWide;
	StartComparisonStage();
}

void CMainApp::StartComparisonStage()
{
	static const char* backendNames[] = { "OpenGL", "Vulkan", "CUDA" };
	CBenchmarkWindow* window = CBenchmarkWindow::GetActiveWindow();
	while (m_comparisonActive && m_comparisonStage < m_comparisonResults.size())
	{
		ReleaseBenchmarkResources();
		CBenchmarkWindow::ResetMeasurements();
		m_comparisonWarmupRemaining = 10;
		m_comparisonStageFrames = 0;
		BackendComparisonResult& result = m_comparisonResults[m_comparisonStage];
		result.status = "Running";
		result.details.clear();
		const uint64_t bytesPerPixel = m_comparisonStage == 1 ? 4 : static_cast<uint64_t>(m_comparisonBytesPerPixel);
		result.bytesPerBatch = static_cast<uint64_t>(m_comparisonWidth) * m_comparisonHeight
			* m_comparisonBufferCount * bytesPerPixel;
		m_status = std::string("Initializing ") + backendNames[m_comparisonStage] + " comparison";

		if (m_comparisonStage == 0)
		{
			m_glBenchmark = new CBenchmarkGL();
			m_glBenchmark->Run();
		}
		else if (m_comparisonStage == 1)
		{
			m_vulkanBenchmark = new CBenchmarkVulkan();
			m_vulkanBenchmark->Run();
		}
		else
		{
			m_cudaBenchmark = new CBenchmarkCUDA();
			m_cudaBenchmark->Run();
		}

		if (window && window->IsBenchmarkActive())
			return;

		result.status = "Failed";
		result.details = m_status.empty() ? "Backend initialization failed" : m_status;
		ReleaseBenchmarkResources();
		++m_comparisonStage;
	}

	if (m_comparisonActive)
	{
		m_comparisonActive = false;
		m_status = "Backend comparison complete";
	}
}

bool CMainApp::IsComparisonActive() const
{
	return m_comparisonActive;
}

bool CMainApp::PrepareComparisonFrame()
{
	if (!m_comparisonActive)
		return false;
	++m_comparisonStageFrames;
	return m_comparisonWarmupRemaining == 0;
}

void CMainApp::CompleteComparisonFrame(bool successful)
{
	if (m_comparisonActive && successful && m_comparisonWarmupRemaining > 0)
		--m_comparisonWarmupRemaining;
}

void CMainApp::UpdateComparisonRun()
{
	if (!m_comparisonActive || m_comparisonStage >= m_comparisonResults.size())
		return;

	if (CBenchmarkWindow::m_gpuThroughputSamples.size() >= 100
		&& CBenchmarkWindow::m_gpuLatencySamplesMs.size() >= 100
		&& CBenchmarkWindow::m_endToEndLatencySamplesMs.size() >= 100)
	{
		BackendComparisonResult& result = m_comparisonResults[m_comparisonStage];
		std::vector<double> throughputs(CBenchmarkWindow::m_gpuThroughputSamples.begin(), CBenchmarkWindow::m_gpuThroughputSamples.begin() + 100);
		std::vector<double> gpuLatencies(CBenchmarkWindow::m_gpuLatencySamplesMs.begin(), CBenchmarkWindow::m_gpuLatencySamplesMs.begin() + 100);
		std::vector<double> endToEndLatencies(CBenchmarkWindow::m_endToEndLatencySamplesMs.begin(), CBenchmarkWindow::m_endToEndLatencySamplesMs.begin() + 100);
		result.sampleCount = static_cast<unsigned int>(throughputs.size());
		result.gpuThroughputMedian = GetMedian(throughputs);
		result.gpuThroughputMean = GetMean(throughputs);
		result.gpuThroughputStdDev = GetStandardDeviation(throughputs);
		result.gpuLatencyMedianMs = GetMedian(gpuLatencies);
		result.gpuLatencyMeanMs = GetMean(gpuLatencies);
		result.endToEndLatencyMedianMs = GetMedian(endToEndLatencies);
		result.endToEndLatencyMeanMs = GetMean(endToEndLatencies);
		result.status = "Complete";
		m_pcieLinkMonitor->Refresh();
		if (m_pcieLinkMonitor->generation && m_pcieLinkMonitor->width)
		{
			m_comparisonPcieGeneration = m_pcieLinkMonitor->generation;
			m_comparisonPcieWidth = m_pcieLinkMonitor->width;
		}
		ReleaseBenchmarkResources();
		++m_comparisonStage;
		StartComparisonStage();
		return;
	}

	if (m_comparisonStageFrames > 1800)
	{
		BackendComparisonResult& result = m_comparisonResults[m_comparisonStage];
		result.status = "Failed";
		result.details = m_status == "Running" || m_status.empty()
			? "Timed out before collecting 100 valid samples"
			: m_status;
		ReleaseBenchmarkResources();
		++m_comparisonStage;
		StartComparisonStage();
	}
}

void CMainApp::DrawComparisonWindow()
{
	if (!m_comparisonWindowOpen)
		return;

	ImGui::SetNextWindowPos(ImVec2(420.0f, 60.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(850.0f, 360.0f), ImGuiCond_FirstUseEver);
	ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.07f, 0.09f, 0.94f));
	if (ImGui::Begin("Backend comparison report", &m_comparisonWindowOpen))
	{
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const ImVec2 windowPos = ImGui::GetWindowPos();
		const ImVec2 windowSize = ImGui::GetWindowSize();
		const float minX = viewport->WorkPos.x;
		const float minY = viewport->WorkPos.y;
		const float maxX = std::max(minX, viewport->WorkPos.x + viewport->WorkSize.x - windowSize.x);
		const float maxY = std::max(minY, viewport->WorkPos.y + viewport->WorkSize.y - windowSize.y);
		ImGui::SetWindowPos(ImVec2(std::min(std::max(windowPos.x, minX), maxX), std::min(std::max(windowPos.y, minY), maxY)), ImGuiCond_Always);
		ImGui::TextWrapped("Source: %s | %d x %d | %d buffers | %d bytes/pixel", m_comparisonSource.c_str(),
			m_comparisonWidth, m_comparisonHeight, m_comparisonBufferCount, m_comparisonBytesPerPixel);
		const std::string pcieDescription = m_comparisonPcieGeneration && m_comparisonPcieWidth
			? "Gen " + std::to_string(m_comparisonPcieGeneration) + " x" + std::to_string(m_comparisonPcieWidth)
			: "Unavailable";
		ImGui::TextWrapped("OpenGL renderer: %s | PCIe: %s", m_comparisonRenderer.c_str(), pcieDescription.c_str());
		ImGui::TextWrapped("Each backend uses 10 warm-up batches and 100 measured batches. Timer scopes differ by API. Vulkan converts source pixels to RGBA staging data, so its bytes per batch may differ.");
		if (m_comparisonActive)
			ImGui::Text("Running %s (stage %u of 3).", 
				m_comparisonResults[m_comparisonStage].backend.c_str(), m_comparisonStage + 1);
		if (ImGui::BeginTable("BackendComparisonTable", 8,
			ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollX))
		{
			ImGui::TableSetupColumn("Backend");
			ImGui::TableSetupColumn("Status");
			ImGui::TableSetupColumn("Samples");
			ImGui::TableSetupColumn("Bytes/batch");
			ImGui::TableSetupColumn("GPU GB/s median +/- SD");
			ImGui::TableSetupColumn("GPU latency median (ms)");
			ImGui::TableSetupColumn("Host batch median (ms)");
			ImGui::TableSetupColumn("GPU timer scope");
			ImGui::TableHeadersRow();
			for (const BackendComparisonResult& result : m_comparisonResults)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn(); ImGui::TextUnformatted(result.backend.c_str());
				ImGui::TableNextColumn(); ImGui::TextUnformatted(result.status.c_str());
				ImGui::TableNextColumn(); ImGui::Text("%u", result.sampleCount);
				ImGui::TableNextColumn(); ImGui::Text("%llu", static_cast<unsigned long long>(result.bytesPerBatch));
				ImGui::TableNextColumn();
				if (result.sampleCount)
					ImGui::Text("%.3f +/- %.3f", result.gpuThroughputMedian, result.gpuThroughputStdDev);
				else ImGui::TextUnformatted("--");
				ImGui::TableNextColumn();
				if (result.sampleCount) ImGui::Text("%.3f", result.gpuLatencyMedianMs);
				else ImGui::TextUnformatted("--");
				ImGui::TableNextColumn();
				if (result.sampleCount) ImGui::Text("%.3f", result.endToEndLatencyMedianMs);
				else ImGui::TextUnformatted("--");
				ImGui::TableNextColumn(); ImGui::TextWrapped("%s", result.timingScope.c_str());
				if (!result.details.empty())
				{
					ImGui::TableNextRow();
					ImGui::TableNextColumn();
					ImGui::TextWrapped("%s: %s", result.backend.c_str(), result.details.c_str());
				}
			}
			ImGui::EndTable();
		}
		ImGui::BeginDisabled(m_comparisonActive || m_comparisonResults.empty());
		if (ImGui::Button("Save results as CSV", ImVec2(-1.0f, 30.0f)))
			SaveComparisonCsv();
		ImGui::EndDisabled();
	}
	ImGui::End();
	ImGui::PopStyleColor();
}

bool CMainApp::SaveComparisonCsv()
{
	std::wstring path;
	std::string error;
	if (!SelectCsvPath(path, error))
	{
		if (!error.empty())
			m_status = error;
		return false;
	}

	FILE* file = nullptr;
	if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file)
	{
		m_status = "Could not open the selected CSV destination";
		return false;
	}

	bool succeeded = std::fputs("backend,status,details,timing_scope,source,width,height,buffers,bytes_per_pixel,bytes_per_batch,pcie_generation,pcie_width,opengl_renderer,sample_count,gpu_throughput_median_GB_s,gpu_throughput_mean_GB_s,gpu_throughput_stddev_GB_s,gpu_latency_median_ms,gpu_latency_mean_ms,host_batch_latency_median_ms,host_batch_latency_mean_ms\n", file) >= 0;
	for (const BackendComparisonResult& result : m_comparisonResults)
	{
		if (!succeeded)
			break;
		succeeded = WriteCsvField(file, result.backend) && std::fputc(',', file) != EOF
			&& WriteCsvField(file, result.status) && std::fputc(',', file) != EOF
			&& WriteCsvField(file, result.details) && std::fputc(',', file) != EOF
			&& WriteCsvField(file, result.timingScope) && std::fputc(',', file) != EOF
			&& WriteCsvField(file, m_comparisonSource) && std::fprintf(file, ",%d,%d,%d,%d,%llu,%u,%u,", m_comparisonWidth,
				m_comparisonHeight, m_comparisonBufferCount, m_comparisonBytesPerPixel,
				static_cast<unsigned long long>(result.bytesPerBatch), m_comparisonPcieGeneration, m_comparisonPcieWidth) >= 0
			&& WriteCsvField(file, m_comparisonRenderer) && std::fprintf(file, ",%u", result.sampleCount) >= 0;
		if (succeeded && result.sampleCount)
			succeeded = std::fprintf(file, ",%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g\n", result.gpuThroughputMedian,
				result.gpuThroughputMean, result.gpuThroughputStdDev, result.gpuLatencyMedianMs, result.gpuLatencyMeanMs,
				result.endToEndLatencyMedianMs, result.endToEndLatencyMeanMs) >= 0;
		else if (succeeded)
			succeeded = std::fputs(",,,,,,,\n", file) >= 0;
	}
	succeeded = succeeded && std::ferror(file) == 0;
	if (std::fclose(file) != 0)
		succeeded = false;
	m_status = succeeded ? "CSV comparison report saved" : "Could not write the CSV comparison report";
	return succeeded;
}

void CMainApp::ReleaseBenchmarkResources()
{
	if (CBenchmarkWindow::GetActiveWindow())
		CBenchmarkWindow::GetActiveWindow()->ClearBenchmarkCallbacks();
	delete m_glBenchmark;
	m_glBenchmark = nullptr;
	delete m_cudaBenchmark;
	m_cudaBenchmark = nullptr;
	delete m_vulkanBenchmark;
	m_vulkanBenchmark = nullptr;
}

void CMainApp::StopBenchmark()
{
	const bool comparisonWasActive = m_comparisonActive;
	if (comparisonWasActive && m_comparisonStage < m_comparisonResults.size())
	{
		m_comparisonResults[m_comparisonStage].status = "Stopped";
		m_comparisonResults[m_comparisonStage].details = "Stopped by user";
	}
	m_comparisonActive = false;
	ReleaseBenchmarkResources();
	m_status = comparisonWasActive ? "Comparison stopped" : "Ready";
}

void CMainApp::SetSize()
{
	const long long bytes = static_cast<long long>(m_imgWidth) * m_imgHeight * m_bytesWide;
	if (bytes <= 0 || bytes > std::numeric_limits<int>::max())
	{
		m_bufferSize = 0;
		m_textureSize = 0;
		m_status = "Source data size exceeds the supported range";
		return;
	}
	m_bufferSize = static_cast<int>(bytes);
	const long long textureBytes = static_cast<long long>(m_textureWidth) * m_textureHeight * m_bytesWide;
	if (textureBytes <= 0 || textureBytes > std::numeric_limits<int>::max())
	{
		m_textureSize = 0;
		m_status = "Texture size exceeds the supported range";
		return;
	}
	m_textureSize = static_cast<int>(textureBytes);
}

void CMainApp::CalcTextureDimensions()
{
	m_textureWidth = m_imgWidth;
	m_textureHeight = m_imgHeight;
	m_numTextures = m_bufferCount;
	SetSize();
}

bool CMainApp::GetTextureCoordinatesByBufferID(unsigned int bufferIndex, float& left, float& right, float& top, float& bottom, unsigned int& textureIndex)
{
	textureIndex = bufferIndex;
	left = 0.0f;
	right = 1.0f;
	bottom = 0.0f;
	top = 1.0f;
	return true;
}

CImage* CMainApp::LoadSourceImage(const std::wstring& fileName)
{
	const size_t extensionPosition = fileName.find_last_of(L'.');
	std::wstring extension = extensionPosition == std::wstring::npos ? L"" : fileName.substr(extensionPosition);
	std::transform(extension.begin(), extension.end(), extension.begin(), [](wchar_t character) { return static_cast<wchar_t>(std::towlower(character)); });
	if (extension == L".tga")
		return LoadTGA(fileName);
	if (extension != L".png" && extension != L".jpg" && extension != L".jpeg")
		return nullptr;

	const HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	const bool uninitializeCom = SUCCEEDED(initResult);
	if (FAILED(initResult) && initResult != RPC_E_CHANGED_MODE)
		return nullptr;

	IWICImagingFactory* factory = nullptr;
	IWICBitmapDecoder* decoder = nullptr;
	IWICBitmapFrameDecode* frame = nullptr;
	IWICFormatConverter* converter = nullptr;
	CImage* image = nullptr;
	HRESULT result = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
	if (SUCCEEDED(result))
		result = factory->CreateDecoderFromFilename(fileName.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
	if (SUCCEEDED(result))
		result = decoder->GetFrame(0, &frame);
	if (SUCCEEDED(result))
		result = factory->CreateFormatConverter(&converter);
	if (SUCCEEDED(result))
		result = converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);

	UINT width = 0;
	UINT height = 0;
	if (SUCCEEDED(result))
		result = converter->GetSize(&width, &height);
	if (SUCCEEDED(result) && (width == 0 || height == 0 || width > MAX_TEXTURE_SIZE || height > MAX_TEXTURE_SIZE || width > std::numeric_limits<UINT>::max() / 4))
		result = E_INVALIDARG;
	if (SUCCEEDED(result))
	{
		const size_t stride = static_cast<size_t>(width) * 4;
		const size_t imageSize = stride * height;
		if (imageSize > std::numeric_limits<UINT>::max())
			result = E_INVALIDARG;
		else
		{
			auto data = std::make_unique<unsigned char[]>(imageSize);
			result = converter->CopyPixels(nullptr, static_cast<UINT>(stride), static_cast<UINT>(imageSize), data.get());
			if (SUCCEEDED(result))
			{
				image = new CImage();
				image->channels = 4;
				image->sizeX = static_cast<int>(width);
				image->sizeY = static_cast<int>(height);
				image->data = data.release();
			}
		}
	}

	if (converter)
		converter->Release();
	if (frame)
		frame->Release();
	if (decoder)
		decoder->Release();
	if (factory)
		factory->Release();
	if (uninitializeCom)
		CoUninitialize();
	return image;
}

CImage* CMainApp::LoadTGA(const std::wstring& fileName)
{
	FILE* file = nullptr;
	if (_wfopen_s(&file, fileName.c_str(), L"rb") != 0 || !file)
		return nullptr;

	unsigned char header[18] = {};
	if (fread(header, sizeof(header), 1, file) != 1)
	{
		fclose(file);
		return nullptr;
	}
	const int width = header[12] | (header[13] << 8);
	const int height = header[14] | (header[15] << 8);
	const int channels = header[16] / 8;
	const int imageType = header[2];
	if (width <= 0 || height <= 0 || (channels != 3 && channels != 4) || (imageType != 2 && imageType != 10))
	{
		fclose(file);
		return nullptr;
	}
	if (fseek(file, header[0], SEEK_CUR) != 0)
	{
		fclose(file);
		return nullptr;
	}

	const size_t pixelCount = static_cast<size_t>(width) * height;
	auto image = std::unique_ptr<CImage>(new CImage());
	image->channels = channels;
	image->sizeX = width;
	image->sizeY = height;
	image->data = new unsigned char[pixelCount * channels];

	if (imageType == 2)
	{
		if (fread(image->data, channels, pixelCount, file) != pixelCount)
		{
			delete[] image->data;
			fclose(file);
			return nullptr;
		}
	}
	else
	{
		size_t outputPixel = 0;
		while (outputPixel < pixelCount)
		{
			unsigned char packet = 0;
			if (fread(&packet, 1, 1, file) != 1)
				break;
			const size_t packetPixels = (packet & 0x7f) + 1;
			if (packetPixels > pixelCount - outputPixel)
				break;
			if (packet & 0x80)
			{
				unsigned char pixel[4];
				if (fread(pixel, channels, 1, file) != 1)
					break;
				for (size_t i = 0; i < packetPixels; ++i)
					memcpy(image->data + (outputPixel + i) * channels, pixel, channels);
			}
			else if (fread(image->data + outputPixel * channels, channels, packetPixels, file) != packetPixels)
				break;
			outputPixel += packetPixels;
		}
		if (outputPixel != pixelCount)
		{
			delete[] image->data;
			fclose(file);
			return nullptr;
		}
	}
	fclose(file);

	for (size_t i = 0; i < pixelCount; ++i)
		std::swap(image->data[i * channels], image->data[i * channels + 2]);
	return image.release();
}
