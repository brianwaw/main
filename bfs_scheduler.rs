use std::collections::BinaryHeap;
use std::cmp::Ordering;
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::Duration;

// Constants
const TIME_QUANTUM: u64 = 10; // ms
const DEFAULT_NICE: i32 = 0;
const MIN_NICE: i32 = -20;
const MAX_NICE: i32 = 19;

/// Process state
#[derive(Debug, Clone, PartialEq)]
enum ProcessState {
    Ready,
    Running,
    Terminated,
}

/// Process control block
#[derive(Debug, Clone)]
struct Process {
    pid: u32,
    name: String,
    nice: i32,
    priority: u32,
    burst_time: u64,
    remaining_burst: u64,
    vruntime: u64,
    deadline: u64,
    state: ProcessState,
}

impl Process {
    fn new(pid: u32, name: &str, nice: i32, burst_time: u64) -> Self {
        let priority = nice_to_priority(nice);
        Process {
            pid,
            name: name.to_string(),
            nice,
            priority,
            burst_time,
            remaining_burst: burst_time,
            vruntime: 0,
            deadline: 0,
            state: ProcessState::Ready,
        }
    }

    fn update_deadline(&mut self, current_time: u64) {
        // Deadline = vruntime + (priority_weight * latency_target)
        // Simplified: deadline = vruntime + (1024 / (priority + 1)) * 100
        let weight = 1024 / (self.priority + 1) as u64;
        self.deadline = self.vruntime + (weight * 100);
    }
}

/// Convert nice value to priority (0-39 scale, lower is higher priority)
fn nice_to_priority(nice: i32) -> u32 {
    let clamped_nice = nice.clamp(MIN_NICE, MAX_NICE);
    // Map nice [-20, 19] to priority [0, 39]
    (clamped_nice + 20) as u32
}

/// Wrapper for BinaryHeap (max-heap), but we want min-heap behavior for deadlines
#[derive(Debug, Clone)]
struct SchedEntry {
    pid: u32,
    deadline: u64,
    inverse_deadline: u64, // For max-heap to act as min-heap
}

impl PartialEq for SchedEntry {
    fn eq(&self, other: &Self) -> bool {
        self.pid == other.pid
    }
}

impl Eq for SchedEntry {}

impl PartialOrd for SchedEntry {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl Ord for SchedEntry {
    fn cmp(&self, other: &Self) -> Ordering {
        // Reverse ordering for min-heap behavior using max-heap
        other.inverse_deadline.cmp(&self.inverse_deadline)
            .then_with(|| self.pid.cmp(&other.pid))
    }
}

/// BFS Scheduler
struct Scheduler {
    runqueue: BinaryHeap<SchedEntry>,
    processes: Arc<Mutex<Vec<Process>>>,
    current_pid: Option<u32>,
    system_time: u64,
    latency_target: u64,
}

impl Scheduler {
    fn new() -> Self {
        Scheduler {
            runqueue: BinaryHeap::new(),
            processes: Arc::new(Mutex::new(Vec::new())),
            current_pid: None,
            system_time: 0,
            latency_target: 100, // ms
        }
    }

    fn add_process(&mut self, process: Process) {
        let mut procs = self.processes.lock().unwrap();
        let pid = process.pid;
        procs.push(process);
        
        // Add to runqueue
        if let Some(proc) = procs.iter().find(|p| p.pid == pid) {
            let entry = SchedEntry {
                pid: proc.pid,
                deadline: proc.deadline,
                inverse_deadline: u64::MAX - proc.deadline,
            };
            self.runqueue.push(entry);
        }
    }

    fn schedule(&mut self) -> Option<u32> {
        while let Some(entry) = self.runqueue.pop() {
            let mut procs = self.processes.lock().unwrap();
            if let Some(proc) = procs.iter_mut().find(|p| p.pid == entry.pid) {
                if proc.state == ProcessState::Ready {
                    proc.state = ProcessState::Running;
                    self.current_pid = Some(proc.pid);
                    return Some(proc.pid);
                }
            }
        }
        None
    }

    fn tick(&mut self) {
        self.system_time += 1;

        let mut procs = self.processes.lock().unwrap();
        
        if let Some(current_pid) = self.current_pid {
            if let Some(proc) = procs.iter_mut().find(|p| p.pid == current_pid) {
                if proc.state == ProcessState::Running {
                    // Execute for 1 time unit
                    if proc.remaining_burst > 0 {
                        proc.remaining_burst -= 1;
                        
                        // Update vruntime based on priority
                        // Higher priority (lower nice) = slower vruntime accumulation
                        let weight = 1024 / (proc.priority + 1) as u64;
                        proc.vruntime += (1024 / weight).max(1);
                    }

                    // Process completed
                    if proc.remaining_burst == 0 {
                        proc.state = ProcessState::Terminated;
                        println!("[{}] Process {} completed at time {}", 
                                self.system_time, proc.name, self.system_time);
                        self.current_pid = None;
                        return;
                    }

                    // Time quantum expired - preempt
                    if self.system_time % TIME_QUANTUM == 0 {
                        proc.state = ProcessState::Ready;
                        proc.update_deadline(self.system_time);
                        self.current_pid = None;
                        
                        // Re-add to runqueue with updated deadline
                        let entry = SchedEntry {
                            pid: proc.pid,
                            deadline: proc.deadline,
                            inverse_deadline: u64::MAX - proc.deadline,
                        };
                        drop(procs);
                        self.runqueue.push(entry);
                        return;
                    }
                }
            }
        }

        // If no current process, try to schedule one
        if self.current_pid.is_none() {
            drop(procs);
            self.schedule();
        }
    }

    fn run(&mut self) {
        println!("Starting BFS Scheduler simulation...");
        println!("Time Quantum: {}ms", TIME_QUANTUM);
        println!("-".repeat(50));

        let mut completed = 0;
        let total_processes = {
            let procs = self.processes.lock().unwrap();
            procs.len()
        };

        while completed < total_processes {
            self.tick();
            
            // Check for completion
            let procs = self.processes.lock().unwrap();
            completed = procs.iter()
                .filter(|p| p.state == ProcessState::Terminated)
                .count();
            
            // Safety check to prevent infinite loop
            if self.system_time > 10000 {
                println!("Safety timeout reached!");
                break;
            }
        }

        println!("-".repeat(50));
        println!("All processes completed at time {}", self.system_time);
        self.print_stats();
    }

    fn print_stats(&self) {
        let procs = self.processes.lock().unwrap();
        println!("\nProcess Statistics:");
        println!("{:<10} {:<15} {:<8} {:<10} {:<10}", "PID", "Name", "Nice", "Burst", "Vruntime");
        for proc in procs.iter() {
            println!("{:<10} {:<15} {:<8} {:<10} {:<10}", 
                    proc.pid, proc.name, proc.nice, proc.burst_time, proc.vruntime);
        }
    }
}

fn main() {
    let mut scheduler = Scheduler::new();

    // Create sample processes with different priorities
    let processes = vec![
        Process::new(1, "HighPriority", -5, 30),   // High priority
        Process::new(2, "Normal1", 0, 25),          // Normal priority
        Process::new(3, "Normal2", 0, 20),          // Normal priority
        Process::new(4, "LowPriority", 10, 35),     // Low priority
        Process::new(5, "Batch", 15, 40),           // Very low priority
    ];

    for process in processes {
        scheduler.add_process(process);
    }

    scheduler.run();
}
