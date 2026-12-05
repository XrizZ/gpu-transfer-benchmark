#include "HighPerformanceCounter.h"
#include <iostream>

CHighPerformanceCounter::CHighPerformanceCounter()
{
	m_lastTick.QuadPart = 0;
	m_cpuFrequency.QuadPart = 0;

	if (!QueryPerformanceFrequency(&m_cpuFrequency) || !QueryPerformanceCounter(&m_lastTick))
		std::cout << "HighPerformanceCounter, timer not supported.";
}

CHighPerformanceCounter::~CHighPerformanceCounter()
{}

//call this function to renew the m_lastTick
void CHighPerformanceCounter::Tick()
{
	QueryPerformanceCounter(&m_lastTick);
}

double CHighPerformanceCounter::GetDeltaInMS()
{
	LARGE_INTEGER currTick;
	QueryPerformanceCounter(&currTick);
	double elapsedTime = ((double)currTick.QuadPart - (double)m_lastTick.QuadPart)/(double)m_cpuFrequency.QuadPart;

	return elapsedTime * 1000.0;
}