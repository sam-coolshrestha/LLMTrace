#ifndef RESOURCE_MONITOR_HPP
#define RESOURCE_MONITOR_HPP

struct MemoryInfo
{
    long totalMemory;
    long availableMemory;
    long usedMemory;
};

MemoryInfo getMemoryInfo();

void displayMemoryInfo();

void startMemoryMonitoring();
void stopMemoryMonitoring();

#endif
