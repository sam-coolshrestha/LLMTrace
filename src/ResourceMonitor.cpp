
#include <iostream>
#include <fstream>
#include <string>
#include <thread>
#include <atomic>
#include <chrono>

#include "ResourceMonitor.hpp"

using namespace std;

atomic<bool> monitoring(false);

thread monitorThread;

struct CPUInfo
{
	long long total;
	long long idle;
};

CPUInfo getCPUInfo()
{
    ifstream file("/proc/stat");

    string cpuLabel;

    long long user, nice, system;
    long long idle, iowait, irq;
    long long softirq, steal;

    file >> cpuLabel
         >> user
         >> nice
         >> system
         >> idle
         >> iowait
         >> irq
         >> softirq
         >> steal;

    CPUInfo cpu;

    cpu.idle = idle + iowait;

    cpu.total =
        user + nice + system +
        idle + iowait + irq +
        softirq + steal;

    return cpu;
}

double calculateCPUUsage(CPUInfo previous, CPUInfo current)
{
    long long totalDifference =
        current.total - previous.total;

    long long idleDifference =
        current.idle - previous.idle;

    if (totalDifference <= 0)
    {
        return 0.0;
    }

    double cpuUsage =
        100.0 *
        (totalDifference - idleDifference) /
        totalDifference;

    return cpuUsage;
}



// Function to read RAM information
MemoryInfo getMemoryInfo()
{
    MemoryInfo memory;

    memory.totalMemory = 0;
    memory.availableMemory = 0;
    memory.usedMemory = 0;

    ifstream file("/proc/meminfo");

    string label;
    long value;
    string unit;

    while (file >> label >> value >> unit)
    {
        if (label == "MemTotal:")
        {
            memory.totalMemory = value;
        }
        else if (label == "MemAvailable:")
        {
            memory.availableMemory = value;
        }
    }

    memory.usedMemory =
        memory.totalMemory - memory.availableMemory;

    return memory;
}


// Function to display RAM snapshot
void displayMemoryInfo()
{
    MemoryInfo memory = getMemoryInfo();

    cout << "\n========== RAM MONITOR ==========\n";

    cout << "Total RAM: "
         << memory.totalMemory / 1024
         << " MB\n";

    cout << "Available RAM: "
         << memory.availableMemory / 1024
         << " MB\n";

    cout << "Used RAM: "
         << memory.usedMemory / 1024
         << " MB\n";

    cout << "================================\n";
}


// Background monitoring function
void monitorRAM()
{
    ofstream file(
        "logs/memory_monitor.csv",
        ios::app
    );

    if (!file.is_open())
    {
        cerr << "Failed to open memory_monitor.csv\n";
        monitoring = false;
        return;
    }

    if (file.tellp() == 0)
    {
        file << "Time_Seconds,Total_RAM_MB,"
             << "Available_RAM_MB,Used_RAM_MB\n"
	     << "Used_RAM_MB\n";
    }

    auto startTime = chrono::steady_clock::now();

    CPUInfo previousCPU = get CPUInfo();

    while (monitoring)
{
    this_thread::sleep_for(
        chrono::seconds(2)
    );

    if (!monitoring)
    {
        break;
    }

    CPUInfo currentCPU = getCPUInfo();

    double cpuUsage =
        calculateCPUUsage(previousCPU, currentCPU);

    previousCPU = currentCPU;

    MemoryInfo memory = getMemoryInfo();


        auto currentTime = chrono::steady_clock::now();

        double elapsedTime =
            chrono::duration<double>(
                currentTime - startTime
            ).count();

        file << elapsedTime << ","
             << cpuUsage << ","
             << memory.totalMemory / 1024 << ","
             << memory.availableMemory / 1024 << ","
             << memory.usedMemory / 1024
             << "\n";

        file.flush();

        
    }

    file.close();
}


// Start background monitoring
void startMemoryMonitoring()
{
    monitoring = true;

    monitorThread = thread(monitorRAM);

    cout << "\nRAM Background Monitoring Started\n";
}


// Stop background monitoring
void stopMemoryMonitoring()
{
    monitoring = false;

    if (monitorThread.joinable())
    {
        monitorThread.join();
    }

    cout << "\nRAM Background Monitoring Stopped\n";
}
