#pragma once
#include <windows.h>

#ifndef HIGHPERFORMANCECOUNTER_H
#define HIGHPERFORMANCECOUNTER_H

class CHighPerformanceCounter
{
	
private:
	LARGE_INTEGER m_cpuFrequency;
	LARGE_INTEGER m_lastTick;
	
public:
	CHighPerformanceCounter();
	~CHighPerformanceCounter();

	void Tick();
	double GetDeltaInMS();
};

#endif
