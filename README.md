# Bakery-Concurrency
A multi-threaded bakery simulation demonstrating classic concurrency problems using POSIX threads. Implements the producer-consumer pattern with multiple synchronization constraints including bounded buffers, mutual exclusion, and resource scheduling.

![C](https://img.shields.io/badge/C-00599C?style=flat&logo=c&logoColor=white)
![POSIX](https://img.shields.io/badge/POSIX-Threads-blue)
![Concurrency](https://img.shields.io/badge/Concurrency-Semaphores-green)

## Problem Description

An office bakery simulation with the following constraints:

| Resource | Capacity |
|----------|----------|
| Ovens | 4 |
| Chefs | 4 |
| Sofa seats | 4 |
| Max customers | 25 |

### Customer Flow
```
Enter → Sit on Sofa → Request Cake → Pay → Leave
```

### Chef Responsibilities
- Bake cakes (2 seconds per cake)
- Accept payments (2 seconds, single cash register)
- **Priority**: Payment over baking

### Timing Constraints
- Customer actions: 1 second each
- Chef actions: 2 seconds each
- Actions are atomic (cannot be interrupted)

## Synchronization Challenges

1. **Bounded Buffer**: Max 25 customers in bakery
2. **Limited Seating**: Only 4 sofa spots, FIFO for standing customers
3. **Producer-Consumer**: Customers request cakes, chefs bake them
4. **Single Resource**: One cash register for all payments
5. **Priority Scheduling**: Chefs prioritize payments over baking
6. **Rendezvous**: Customer waits for chef to complete action

## Architecture

```
┌─────────────────────────────────────────────────────────────────┐
│                        Bakery Monitor                           │
├─────────────────────────────────────────────────────────────────┤
│  Queues:                                                        │
│    standing_queue  →  Customers waiting for sofa (FIFO)         │
│    baking_queue    →  Customers waiting for cake (FIFO)         │
│    payment_queue   →  Customers waiting to pay (FIFO)           │
├─────────────────────────────────────────────────────────────────┤
│  Resources:                                                     │
│    total_customers  (0-25)                                      │
│    sofa_count       (0-4)                                       │
│    available_chefs  (0-4)                                       │
│    register_busy    (0-1)                                       │
├─────────────────────────────────────────────────────────────────┤
│  Condition Variables:                                           │
│    cv_bakery_not_full  →  Signal when customer leaves           │
│    cv_sofa_not_full    →  Signal when sofa frees up             │
│    cv_chef_task        →  Signal chefs for work                 │
│    cv_register_free    →  Signal when register available        │
└─────────────────────────────────────────────────────────────────┘
           │                              │
           ▼                              ▼
   ┌───────────────┐              ┌───────────────┐
   │ Customer      │              │ Chef Threads  │
   │ Threads (N)   │              │ (4 threads)   │
   └───────────────┘              └───────────────┘
```

## Data Structures

### CustomerInfo
```c
struct CustomerInfo {
    int id;                    // Customer ID
    int arrival_time;          // When customer arrives
    pthread_t thread;          // Thread handle
    pthread_mutex_t state_lock;// Per customer lock
    pthread_cond_t cv_wait;    // Wait for chef actions
    int cake_ready;            // Flag: cake done
    int payment_done;          // Flag: payment accepted
    int on_sofa;              // Flag: seated on sofa
};
```

### Bakery (Monitor)
```c
struct Bakery {
    pthread_mutex_t lock;
    int total_customers;       // Current customer count
    int available_chefs;       // Free chefs for baking
    int register_busy;         // Cash register state
    int sofa_count;           // Occupied sofa seats
    Queue* standing_queue;     // Waiting for sofa
    Queue* baking_queue;       // Waiting for cake
    Queue* payment_queue;      // Waiting to pay
    // Condition variables...
};
```

## Build

```bash
make        # Build bakery executable
make clean  # Remove build artifacts
```

## Usage

```bash
./bakery < input.txt
```

### Input Format
```
<timestamp> Customer <id>
...
<EOF>
```

### Example Input
```
10 Customer 1
11 Customer 2
12 Customer 3
<EOF>
```

### Example Output
```
10 Customer 1 enters
11 Customer 2 enters
11 Customer 1 sits
12 Customer 2 sits
12 Customer 1 requests cake
12 Customer 3 enters
13 Chef 2 bakes for Customer 1
13 Customer 3 sits
13 Customer 2 requests cake
14 Chef 1 bakes for Customer 2
14 Customer 3 requests cake
15 Customer 1 pays
15 Chef 3 bakes for Customer 3
16 Customer 2 pays
16 Chef 2 accepts payment for Customer 1
17 Customer 3 pays
18 Customer 1 leaves
18 Chef 1 accepts payment for Customer 2
20 Customer 2 leaves
20 Chef 3 accepts payment for Customer 3
22 Customer 3 leaves
```

## Thread Model

### Customer Thread Lifecycle
```
1. Sleep until arrival_time
2. Wait if bakery full (MAX_CUSTOMERS)
3. Enter bakery, increment total_customers
4. If sofa available: sit immediately
   Else: join standing_queue, wait for signal
5. Request cake, join baking_queue
6. Wait on cv_wait until cake_ready=1
7. Pay, join payment_queue
8. Wait on cv_wait until payment_done=1
9. Leave, decrement total_customers
10. Signal standing customer if any
```

### Chef Thread Lifecycle
```
while (bakery_open || tasks_pending):
    Wait on cv_chef_task
    
    if (payment_queue not empty):
        Wait for register_busy=0
        Set register_busy=1
        Accept payment (2s)
        Set customer.payment_done=1
        Signal customer.cv_wait
        Set register_busy=0
        
    elif (baking_queue not empty && available_chefs > 0):
        Decrement available_chefs
        Bake cake (2s)
        Set customer.cake_ready=1
        Signal customer.cv_wait
        Increment available_chefs
```

## Synchronization Primitives

| Primitive | Purpose |
|-----------|---------|
| `g_bakery.lock` | Protect all shared state |
| `g_output_lock` | Serialize console output |
| `cv_bakery_not_full` | Wait when at capacity |
| `cv_chef_task` | Wake chefs for work |
| `cv_register_free` | Single register access |
| `customer.cv_wait` | Per-customer rendezvous |

## File Structure

```
Bakery-Concurrency/
├── main.c      # Entry point, input parsing, thread creation
├── bakery.c    # Customer/chef thread logic, queue operations
├── bakery.h    # Data structures, constants, declarations
├── Makefile    # Build configuration
└── README.md
```

## Concurrency Concepts Demonstrated

1. **Monitor Pattern**: Bakery struct with mutex + condition variables
2. **Producer-Consumer**: Customers produce requests, chefs consume
3. **Bounded Buffer**: Max 25 customers enforced with CV
4. **Reader-Writer Variant**: Multiple chefs can bake, single register
5. **FIFO Scheduling**: Queues ensure fairness
6. **Rendezvous**: Customer waits for specific chef action

## Edge Cases Handled

- Bakery at full capacity (25 customers)
- Sofa full (4 seats occupied)
- All chefs busy baking
- Multiple customers requesting payment simultaneously
- Graceful shutdown when all customers done

## Dependencies

- POSIX Threads (pthread)
- Standard C library
- Linux/Unix environment

## License

MIT License
