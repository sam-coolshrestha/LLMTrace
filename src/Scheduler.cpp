#include "Scheduler.hpp"

#include <queue>
#include <iostream>
#include <algorithm>

using namespace std;

struct TaskState
{
    Task task;
    int remainingTokens;
    int sliceNumber;
};

vector<RRSlice> generateRoundRobin(
    const vector<Task>& tasks,
    int quantum
)
{
    vector<RRSlice> schedule;
    queue<TaskState> readyQueue;

    if (quantum <= 0)
    {
        cerr << "Error: Quantum must be greater than zero.\n";
        return schedule;
    }

    // Add all tasks to the initial ready queue.
    // This simulation assumes all tasks are ready at time 0.
    for (const Task& task : tasks)
    {
        readyQueue.push({
            task,
            task.maxTokens,
            0
        });
    }

    cout << "\n========== ROUND ROBIN SCHEDULER ==========\n";
    cout << "Token Quantum: " << quantum << "\n";

    while (!readyQueue.empty())
    {
        TaskState current = readyQueue.front();
        readyQueue.pop();

        // Allocate one quantum or whatever tokens remain.
        int tokensAllocated =
            min(quantum, current.remainingTokens);

        current.remainingTokens -= tokensAllocated;
        current.sliceNumber++;

        // Record this scheduling turn.
        RRSlice slice;

        slice.taskId = current.task.id;
        slice.sliceNumber = current.sliceNumber;
        slice.tokensAllocated = tokensAllocated;
        slice.remainingTokens = current.remainingTokens;

        schedule.push_back(slice);

        cout << "Task " << current.task.id
             << " | Slice " << current.sliceNumber
             << " | Tokens: " << tokensAllocated
             << " | Remaining: " << current.remainingTokens
             << "\n";

        // If the task still has work, put it back in the queue.
        if (current.remainingTokens > 0)
        {
            readyQueue.push(current);
        }
    }

    cout << "==========================================\n";

    return schedule;
}
