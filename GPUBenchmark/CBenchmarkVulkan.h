#pragma once

class CBenchmarkVulkan
{
public:
	CBenchmarkVulkan();
	~CBenchmarkVulkan();

	void Run();

private:
	static bool Initialize();
	static bool RecordUploads();
	static bool SubmitUploads();
	static void Shutdown();
};
