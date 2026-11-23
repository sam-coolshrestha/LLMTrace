
#include <iostream>
#include <string>
#include <fstream>
#include <chrono>
#include <vector>
#include <algorithm>
#include <thread> 
#include <iomanip>

#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include "Scheduler.hpp"
#include "Task.hpp"
#include "ResourceMonitor.hpp"
#include "PriorityScheduler.hpp"
#include "Comparison.hpp"
#include "AdmissionController.hpp"

using namespace std;
using json = nlohmann::json;


// Function to receive API response
size_t WriteCallback(void* contents,
                     size_t size,
                     size_t nmemb,
                     string* output)
{
    size_t totalSize = size * nmemb;

    output->append((char*)contents, totalSize);

    return totalSize;
}


// Function to escape text for CSV
string escapeCSV(string text)
{
    string escaped;

    for (char ch : text)
    {
        if (ch == '"')
        {
            escaped += "\"\"";
        }
        else
        {
            escaped += ch;
        }
    }

    return escaped;
}


// Function to execute one task using Ollama
void executeTask(Task task)
{
    cout << "\n====================================\n";
    cout << "Executing Task ID: " << task.id << "\n";
    cout << "Task Type: " << task.type << "\n";
    cout << "Priority: " << task.priority << "\n";
    cout << "Maximum Tokens: " << task.maxTokens << "\n";
    cout << "====================================\n";

    cout << "Prompt: " << task.prompt << "\n";

    CURL* curl = curl_easy_init();

    if (!curl)
    {
        cerr << "Failed to initialize CURL\n";
        return;
    }

    string response;

    // Prepare JSON request
    json requestData;

    requestData["model"] = "gemma4:e2b";
    requestData["prompt"] = task.prompt;
    requestData["think"] = false;
    requestData["stream"] = false;

    // Limit the maximum generated tokens
    requestData["options"]["num_predict"] = task.maxTokens;

    string requestBody = requestData.dump();


    // Set API endpoint
    curl_easy_setopt(
        curl,
        CURLOPT_URL,
        "http://localhost:11434/api/generate"
    );


    // Set POST request
    curl_easy_setopt(
        curl,
        CURLOPT_POST,
        1L
    );

    curl_easy_setopt(
        curl,
        CURLOPT_POSTFIELDS,
        requestBody.c_str()
    );


    // Receive response
    curl_easy_setopt(
        curl,
        CURLOPT_WRITEFUNCTION,
        WriteCallback
    );

    curl_easy_setopt(
        curl,
        CURLOPT_WRITEDATA,
        &response
    );


    // Set headers
    struct curl_slist* headers = nullptr;

    headers = curl_slist_append(
        headers,
        "Content-Type: application/json"
    );

    curl_easy_setopt(
        curl,
        CURLOPT_HTTPHEADER,
        headers
    );


    // Measure request latency
    auto start = chrono::steady_clock::now();

    CURLcode result = curl_easy_perform(curl);

    auto end = chrono::steady_clock::now();

    double latency =
        chrono::duration<double, milli>(
            end - start
        ).count();


    if (result == CURLE_OK)
    {
        long httpStatus = 0;

        curl_easy_getinfo(
            curl,
            CURLINFO_RESPONSE_CODE,
            &httpStatus
        );


        if (httpStatus != 200)
        {
            cerr << "HTTP Error: " << httpStatus << "\n";
        }
        else
        {
            try
            {
                json output = json::parse(response);

                string generatedText =
                    output.value("response", string(""));

                long long evalCount =
                    output.value("eval_count", 0LL);

                long long evalDuration =
                    output.value("eval_duration", 0LL);


                double tokensPerSecond = 0.0;

                if (evalDuration > 0)
                {
                    tokensPerSecond =
                        evalCount /
                        (evalDuration / 1e9);
                }


                cout << "\n========== LLM RESPONSE ==========\n";

                cout << generatedText << "\n";


                cout << "\n========== PERFORMANCE METRICS ==========\n";

                cout << "Task ID: "
                     << task.id << "\n";

                cout << "Model: Gemma 4 E2B\n";

                cout << "Request Latency: "
                     << latency << " ms\n";

                cout << "Generated Tokens: "
                     << evalCount << "\n";

                cout << "Generation Speed: "
                     << tokensPerSecond
                     << " tokens/sec\n";

                cout << "Inference Duration: "
                     << evalDuration / 1e6
                     << " ms\n";


                // Save metrics to CSV
                ofstream file(
                    "logs/metrics.csv",
                    ios::app
                );


                if (file.tellp() == 0)
                {
                    file << "Task_ID,Task_Type,Prompt,Latency_ms,"
                         << "Generated_Tokens,Inference_ms,"
                         << "Tokens_Per_Second\n";
                }


                string escapedPrompt =
                    escapeCSV(task.prompt);


                file << task.id << ","
                     << task.type << ","
                     << "\"" << escapedPrompt << "\","
                     << latency << ","
                     << evalCount << ","
                     << evalDuration / 1e6 << ","
                     << tokensPerSecond << "\n";


                file.close();

                cout << "\nMetrics saved to logs/metrics.csv\n";
            }
            catch (const exception& e)
            {
                cerr << "JSON Parsing Error: "
                     << e.what() << "\n";
            }
        }
    }
    else
    {
        cerr << "Ollama API Error: "
             << curl_easy_strerror(result)
             << "\n";
    }


    // Cleanup
    curl_slist_free_all(headers);

    curl_easy_cleanup(curl);
}


// Main function
int main()
{
    cout << "====================================\n";
    cout << "          LLM TRACE ENGINE          \n";
    cout << "====================================\n";


    // Initialize CURL
    curl_global_init(CURL_GLOBAL_DEFAULT);
    displayMemoryInfo();


    // Create workload tasks
    vector<Task> tasks;


    Task t1 = {
        1,
        "Interactive",
        "Explain FCFS scheduling in 2 sentences.",
        3,
        150,
        0.0
    };


    Task t2 = {
        2,
        "Long Generation",
        "Explain CPU scheduling algorithms in simple language.",
        1,
        350,
        1.0
    };


    Task t3 = {
        3,
        "Background",
        "Summarize the concept of deadlock in operating systems.",
        2,
        250,
        2.0
    };


    // Add tasks to vector
    tasks.push_back(t1);
    tasks.push_back(t2);
    tasks.push_back(t3);





// ==========================================
// PHASE 6.3: ADMISSION POLICY TESTING
// ==========================================

cout << "\n========== PHASE 6.3 POLICY TEST ==========\n";

if (!tasks.empty())
{
    const Task& testTask = tasks[0];

    // Test 1: Normal admission
    AdmissionResult admitTest = checkAdmission(
        testTask,
        1024.0,     // RAM safety reserve
        2000.0      // Maximum task memory
    );

    cout << "\n--- TEST 1: NORMAL CONDITIONS ---\n";
    cout << "Task: " << testTask.id << "\n";
    cout << "Decision: "
         << decisionToString(admitTest.decision) << "\n";
    cout << "Reason: " << admitTest.reason << "\n";


    // Test 2: Force a DEFER decision for policy testing
    AdmissionResult deferTest = checkAdmission(
        testTask,
        100000000.0,  // Artificially high safety reserve
        2000.0
    );

    cout << "\n--- TEST 2: INSUFFICIENT MEMORY ---\n";
    cout << "Task: " << testTask.id << "\n";
    cout << "Decision: "
         << decisionToString(deferTest.decision) << "\n";
    cout << "Reason: " << deferTest.reason << "\n";


    // Test 3: Force a REJECT decision for policy testing
    AdmissionResult rejectTest = checkAdmission(
        testTask,
        1024.0,
        1.0             // Artificially low hard memory limit
    );

    cout << "\n--- TEST 3: HARD MEMORY LIMIT ---\n";
    cout << "Task: " << testTask.id << "\n";
    cout << "Decision: "
         << decisionToString(rejectTest.decision) << "\n";
    cout << "Reason: " << rejectTest.reason << "\n";
}

cout << "\n=========================================\n";




// Phase 6.1: Task Memory Estimation
cout << "\n========== TASK MEMORY ESTIMATES ==========\n";

for (const Task& task : tasks)
{
    double estimatedMemory = estimateTaskMemoryMB(task);

    cout << "Task " << task.id
         << " (" << task.type << ")"
         << " | Max Tokens: " << task.maxTokens
         << " | Estimated Memory: "
         << estimatedMemory << " MB\n";
}

cout << "========================================\n";


// ================= PRIORITY SCHEDULING =================

vector<Task> prioritySchedule =
    generatePrioritySchedule(tasks);

// Save Priority Scheduling trace to CSV
ofstream priorityFile(
    "logs/priority_trace.csv",
    ios::trunc
);

if (priorityFile.is_open())
{
    priorityFile << "Task_ID,Task_Type,Priority,Arrival_Time\n";

    for (const Task& task : prioritySchedule)
    {
        priorityFile << task.id << ","
                    << task.type << ","
                    << task.priority << ","
                    << task.arrivalTime << "\n";
    }

    priorityFile.close();

    cout << "\nPriority trace saved to "
         << "logs/priority_trace.csv\n";
}
else
{
    cerr << "Unable to create Priority trace file\n";
}


// ================= ROUND ROBIN SIMULATION =================

int timeQuantum = 25;

vector<RRSlice> rrSchedule =
    generateRoundRobin(tasks, timeQuantum);

// Save Round Robin schedule to CSV
ofstream rrFile(
    "logs/round_robin_trace.csv",
    ios::trunc
);

if (rrFile.is_open())
{
    rrFile << "Task_ID,Slice_Number,Tokens_Allocated,"
           << "Remaining_Tokens\n";

    for (const RRSlice& slice : rrSchedule)
    {
        rrFile << slice.taskId << ","
               << slice.sliceNumber << ","
               << slice.tokensAllocated << ","
               << slice.remainingTokens << "\n";
    }

    rrFile.close();

    cout << "\nRound Robin trace saved to "
         << "logs/round_robin_trace.csv\n";
}
else
{
    cerr << "Unable to create Round Robin trace file\n";
}



    cout << "\n========== WORKLOAD GENERATED ==========\n";

    cout << "Total Tasks: " << tasks.size() << "\n";


    // Display all tasks
    for (const Task& task : tasks)
    {
        cout << "\nTask ID: " << task.id << "\n";
        cout << "Type: " << task.type << "\n";
        cout << "Prompt: " << task.prompt << "\n";
        cout << "Priority: " << task.priority << "\n";
        cout << "Arrival Time: " << task.arrivalTime << "\n";
    }


    // FCFS Scheduling
    cout << "\n========== FCFS SCHEDULING ==========\n";


    sort(
        tasks.begin(),
        tasks.end(),
        [](const Task& a, const Task& b)
        {
            return a.arrivalTime < b.arrivalTime;
        }
    );


    cout << "\nFCFS Execution Order:\n";


    for (const Task& task : tasks)
    {
        cout << "Task " << task.id
             << " -> Arrival Time: "
             << task.arrivalTime << "\n";
    }

// Compare FCFS, Round Robin, and Priority Scheduling
compareSchedulers(tasks);


    // Start RAM and CPU background monitoring
startMemoryMonitoring();

cout << "\n========== EXECUTION STARTED ==========\n";

// Start scheduler clock
auto schedulerStart = chrono::steady_clock::now();

// Open scheduling metrics CSV
ofstream schedulingFile(
    "logs/scheduling_metrics.csv",
    ios::app
);

// Add header if file is empty
if (schedulingFile.tellp() == 0)
{
    schedulingFile
        << "Algorithm,Task_ID,Arrival_Time,"
        << "Start_Time,Completion_Time,"
        << "Waiting_Time,Turnaround_Time,"
        << "Response_Time\n";
}

// FCFS execution
for (const Task& task : tasks)
{
    // Wait until task's simulated arrival time
    auto arrivalPoint = schedulerStart +
        chrono::duration_cast<chrono::steady_clock::duration>(
            chrono::duration<double>(task.arrivalTime)
        );

    this_thread::sleep_until(arrivalPoint);

    // Record actual task start time
    auto taskStart = chrono::steady_clock::now();

    double startTime =
        chrono::duration<double>(
            taskStart - schedulerStart
        ).count();

    // Execute LLM inference
    executeTask(task);

    // Record completion time
    auto taskEnd = chrono::steady_clock::now();

    double completionTime =
        chrono::duration<double>(
            taskEnd - schedulerStart
        ).count();

    // Calculate scheduling metrics
    double waitingTime =
        startTime - task.arrivalTime;

    double turnaroundTime =
        completionTime - task.arrivalTime;

    double responseTime =
        startTime - task.arrivalTime;

    // Display scheduling metrics
    cout << "\n========== SCHEDULING METRICS ==========\n";

    cout << "Algorithm: FCFS\n";

    cout << "Task ID: "
         << task.id << "\n";

    cout << "Waiting Time: "
         << waitingTime << " seconds\n";

    cout << "Turnaround Time: "
         << turnaroundTime << " seconds\n";

    cout << "Response Time: "
         << responseTime << " seconds\n";

    // Save metrics
    schedulingFile
        << "FCFS,"
        << task.id << ","
        << task.arrivalTime << ","
        << startTime << ","
        << completionTime << ","
        << waitingTime << ","
        << turnaroundTime << ","
        << responseTime << "\n";

    schedulingFile.flush();
}

schedulingFile.close();

// Stop resource monitoring
stopMemoryMonitoring();



    cout << "\n====================================\n";
    cout << "All Tasks Executed Successfully!\n";
    cout << "====================================\n";


    // Cleanup CURL
    curl_global_cleanup();


    return 0;
}
