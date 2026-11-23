#include "AdmissionController.hpp"

#include <fstream>
#include <sstream>

using namespace std;

// Phase 6.1: Memory estimation
double estimateTaskMemoryMB(const Task& task)
{
    const double BASE_MEMORY_MB = 50.0;
    const double MEMORY_PER_TOKEN_MB = 0.05;

    return BASE_MEMORY_MB +
           (task.maxTokens * MEMORY_PER_TOKEN_MB);
}

// Read available RAM from Linux /proc/meminfo
double getAvailableRAM_MB()
{
    ifstream file("/proc/meminfo");
    string line;

    while (getline(file, line))
    {
        if (line.find("MemAvailable:") == 0)
        {
            string label;
            double memoryKB;

            stringstream ss(line);
            ss >> label >> memoryKB;

            return memoryKB / 1024.0;
        }
    }

    // Return 0 if RAM information cannot be read
    return 0.0;
}

// Phase 6.2: Admission Controller
AdmissionResult checkAdmission(
    const Task& task,
    double safetyReserveMB,
    double maxTaskMemoryMB
)
{
    AdmissionResult result;

    result.availableRAM = getAvailableRAM_MB();
    result.estimatedTaskRAM = estimateTaskMemoryMB(task);
    result.safetyReserve = safetyReserveMB;

    // Reject tasks that exceed the configured hard task limit
    if (result.estimatedTaskRAM > maxTaskMemoryMB)
    {
        result.decision = AdmissionDecision::REJECT;
        result.reason = "Task exceeds the maximum memory limit";
        return result;
    }

    // If RAM could not be read, fail safely
    if (result.availableRAM <= 0.0)
    {
        result.decision = AdmissionDecision::DEFER;
        result.reason = "Unable to determine available system RAM";
        return result;
    }

    // Calculate RAM that can be used without crossing the reserve
    double usableRAM =
        result.availableRAM - result.safetyReserve;

    // Admit only if sufficient RAM remains after the safety reserve
    if (usableRAM >= result.estimatedTaskRAM)
    {
        result.decision = AdmissionDecision::ADMIT;
        result.reason = "Sufficient memory available";
    }
    else
    {
        result.decision = AdmissionDecision::DEFER;
        result.reason = "Insufficient available RAM; wait and retry";
    }

    return result;
}

// Convert decision enum to text
string decisionToString(AdmissionDecision decision)
{
    switch (decision)
    {
        case AdmissionDecision::ADMIT:
            return "ADMIT";

        case AdmissionDecision::DEFER:
            return "DEFER";

        case AdmissionDecision::REJECT:
            return "REJECT";
    }

    return "UNKNOWN";
}
