/*
 * bakery.h
 * Data structures and declarations for bakery concurrency simulation
 */

#ifndef BAKERY_H
#define BAKERY_H

#include <pthread.h>
#include <time.h>

// bakery configuration
#define MAX_CUSTOMERS 25
#define SOFA_CAPACITY 4
#define NUM_CHEFS 4

// forward declarations
typedef struct CustomerInfo CustomerInfo;
typedef struct Node Node;
typedef struct Queue Queue;
typedef struct Bakery Bakery;

// queue node for FIFO ordering
struct Node {
    CustomerInfo* customer;
    Node* next;
};

// simple FIFO queue implementation
struct Queue {
    Node *front, *rear;
    int size;
};

// per customer state and synchronization
struct CustomerInfo {
    int id;
    int arrival_time;
    pthread_t thread;
    
    // per customer lock and condition variable for rendezvous
    pthread_mutex_t state_lock;
    pthread_cond_t cv_wait;
    
    // state flags set by chefs
    int cake_ready;
    int payment_done;
    int on_sofa;
};

// bakery monitor holding all shared state
struct Bakery {
    pthread_mutex_t lock;
    
    // resource counts
    int total_customers;   // current customers in bakery
    int available_chefs;   // chefs free to bake
    int register_busy;     // 0 free, 1 in use
    int sofa_count;        // occupied sofa seats

    // customer queues
    Queue* standing_queue;  // waiting for sofa seat
    Queue* baking_queue;    // waiting for cake
    Queue* payment_queue;   // waiting to pay
    
    // condition variables for synchronization
    pthread_cond_t cv_bakery_not_full;   // wait when at capacity
    pthread_cond_t cv_sofa_not_full;     // wait for sofa seat
    pthread_cond_t cv_chef_task;         // signal chefs for work
    pthread_cond_t cv_register_free;     // wait for cash register
};

// global state
extern Bakery g_bakery;
extern time_t g_start_time;
extern pthread_mutex_t g_output_lock;
extern int g_bakery_open;
extern int g_customer_threads_active;
extern pthread_mutex_t g_customer_count_lock;

// helper functions defined in main.c
long get_time(void);
void print_action(int id, const char* type, const char* action);

// bakery functions defined in bakery.c
void init_bakery(void);
void* customer_thread(void* arg);
void* chef_thread(void* arg);
Queue* createQueue(void);
void enqueue(Queue* q, CustomerInfo* customer);
CustomerInfo* dequeue(Queue* q);
int isQueueEmpty(Queue* q);

#endif
