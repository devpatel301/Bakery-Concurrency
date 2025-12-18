/*
 * bakery.c
 * Customer and chef thread logic with queue operations
 */

#include "bakery.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

// global state definitions
Bakery g_bakery;
time_t g_start_time;
pthread_mutex_t g_output_lock;
int g_bakery_open = 1;
int g_customer_threads_active = 0;
pthread_mutex_t g_customer_count_lock;

// create empty queue
Queue* createQueue(void) {
    Queue* q = (Queue*)malloc(sizeof(Queue));
    q->front = q->rear = NULL;
    q->size = 0;
    return q;
}

// add customer to back of queue
void enqueue(Queue* q, CustomerInfo* customer) {
    Node* temp = (Node*)malloc(sizeof(Node));
    temp->customer = customer;
    temp->next = NULL;
    q->size++;
    if (q->rear == NULL) {
        q->front = q->rear = temp;
        return;
    }
    q->rear->next = temp;
    q->rear = temp;
}

// remove customer from front of queue
CustomerInfo* dequeue(Queue* q) {
    if (q->front == NULL) {
        return NULL;
    }
    Node* temp = q->front;
    CustomerInfo* customer = temp->customer;
    q->front = q->front->next;
    q->size--;
    if (q->front == NULL) {
        q->rear = NULL;
    }
    free(temp);
    return customer;
}

// check if queue is empty
int isQueueEmpty(Queue* q) {
    return q->front == NULL;
}

// initialize bakery state and synchronization primitives
void init_bakery(void) {
    pthread_mutex_init(&g_bakery.lock, NULL);
    
    g_bakery.total_customers = 0;
    g_bakery.available_chefs = NUM_CHEFS;
    g_bakery.register_busy = 0;
    g_bakery.sofa_count = 0;

    g_bakery.standing_queue = createQueue();
    g_bakery.baking_queue = createQueue();
    g_bakery.payment_queue = createQueue();

    pthread_cond_init(&g_bakery.cv_bakery_not_full, NULL);
    pthread_cond_init(&g_bakery.cv_sofa_not_full, NULL);
    pthread_cond_init(&g_bakery.cv_chef_task, NULL);
    pthread_cond_init(&g_bakery.cv_register_free, NULL);

    pthread_mutex_init(&g_output_lock, NULL);
    pthread_mutex_init(&g_customer_count_lock, NULL);
}

// customer thread: enters, sits, gets cake, pays, leaves
void* customer_thread(void* arg) {
    CustomerInfo* me = (CustomerInfo*)arg;
    int stood_up = 0;

    // wait until arrival time
    long sleep_time = me->arrival_time - get_time();
    if (sleep_time > 0) {
        sleep(sleep_time);
    }

    // step 1: enter bakery (wait if at capacity)
    pthread_mutex_lock(&g_bakery.lock);
    while (g_bakery.total_customers >= MAX_CUSTOMERS) {
        pthread_cond_wait(&g_bakery.cv_bakery_not_full, &g_bakery.lock);
    }
    g_bakery.total_customers++;
    print_action(me->id, "Customer", "enters");
    pthread_mutex_unlock(&g_bakery.lock);
    sleep(1);

    // step 2: try to sit on sofa or stand and wait
    pthread_mutex_lock(&g_bakery.lock);
    if (g_bakery.sofa_count < SOFA_CAPACITY) {
        // sofa has space, sit immediately
        g_bakery.sofa_count++;
        me->on_sofa = 1;
        print_action(me->id, "Customer", "sits");
        pthread_mutex_unlock(&g_bakery.lock);
        sleep(1);
    } else {
        // sofa full, join standing queue
        enqueue(g_bakery.standing_queue, me);
        stood_up = 1;
        pthread_mutex_unlock(&g_bakery.lock);
        sleep(1);

        // wait for signal from leaving customer
        pthread_mutex_lock(&me->state_lock);
        while (me->on_sofa == 0) {
            pthread_cond_wait(&me->cv_wait, &me->state_lock);
        }
        pthread_mutex_unlock(&me->state_lock);
    }
    
    // if we were standing, now we can sit
    if (stood_up) {
        print_action(me->id, "Customer", "sits");
        sleep(1);
    }

    // step 3: request cake
    print_action(me->id, "Customer", "requests cake");
    sleep(1);
    
    // add to baking queue and signal chef
    pthread_mutex_lock(&g_bakery.lock);
    enqueue(g_bakery.baking_queue, me);
    pthread_cond_signal(&g_bakery.cv_chef_task);
    pthread_mutex_unlock(&g_bakery.lock);

    // wait for cake to be ready
    pthread_mutex_lock(&me->state_lock);
    while (me->cake_ready == 0) {
        pthread_cond_wait(&me->cv_wait, &me->state_lock);
    }
    pthread_mutex_unlock(&me->state_lock);

    // step 4: pay for cake
    print_action(me->id, "Customer", "pays");
    sleep(1);
    
    // add to payment queue and signal chef
    pthread_mutex_lock(&g_bakery.lock);
    enqueue(g_bakery.payment_queue, me);
    pthread_cond_signal(&g_bakery.cv_chef_task);
    pthread_mutex_unlock(&g_bakery.lock);

    // wait for payment to be processed
    pthread_mutex_lock(&me->state_lock);
    while (me->payment_done == 0) {
        pthread_cond_wait(&me->cv_wait, &me->state_lock);
    }
    pthread_mutex_unlock(&me->state_lock);

    // step 5: leave bakery
    pthread_mutex_lock(&g_bakery.lock);
    g_bakery.total_customers--;
    g_bakery.sofa_count--;
    print_action(me->id, "Customer", "leaves");
    
    // signal that bakery has space
    pthread_cond_signal(&g_bakery.cv_bakery_not_full); 
    
    // if someone standing, let them sit
    if (!isQueueEmpty(g_bakery.standing_queue)) {
        CustomerInfo* standing_c = dequeue(g_bakery.standing_queue);
        g_bakery.sofa_count++;
        
        // signal the specific standing customer
        pthread_mutex_lock(&standing_c->state_lock);
        standing_c->on_sofa = 1;
        pthread_cond_signal(&standing_c->cv_wait);
        pthread_mutex_unlock(&standing_c->state_lock);
    }
    pthread_mutex_unlock(&g_bakery.lock);

    // cleanup
    pthread_mutex_destroy(&me->state_lock);
    pthread_cond_destroy(&me->cv_wait);
    free(me);

    // decrement active thread count
    pthread_mutex_lock(&g_customer_count_lock);
    g_customer_threads_active--;
    pthread_mutex_unlock(&g_customer_count_lock);
    
    return NULL;
}

// chef thread: prioritizes payment over baking
void* chef_thread(void* arg) {
    int id = *(int*)arg;
    CustomerInfo* c;

    while (1) {
        pthread_mutex_lock(&g_bakery.lock);

        // wait for task: payment queue OR (baking queue with free chef)
        while (isQueueEmpty(g_bakery.payment_queue) && 
               (isQueueEmpty(g_bakery.baking_queue) || g_bakery.available_chefs == 0) &&
               g_bakery_open) {
            pthread_cond_wait(&g_bakery.cv_chef_task, &g_bakery.lock);
        }

        // check if bakery closed and no pending tasks
        if (!g_bakery_open && isQueueEmpty(g_bakery.payment_queue) && isQueueEmpty(g_bakery.baking_queue)) {
            pthread_mutex_unlock(&g_bakery.lock);
            break;
        }

        // priority 1: handle payment (single register)
        if (!isQueueEmpty(g_bakery.payment_queue)) {
            c = dequeue(g_bakery.payment_queue);

            // wait for register to be free
            while (g_bakery.register_busy) {
                pthread_cond_wait(&g_bakery.cv_register_free, &g_bakery.lock);
            }
            g_bakery.register_busy = 1;

            pthread_mutex_unlock(&g_bakery.lock);

            // accept payment (2 seconds)
            char action_msg[100];
            snprintf(action_msg, 100, "accepts payment for Customer %d", c->id);
            print_action(id, "Chef", action_msg);
            sleep(2);

            // signal customer payment complete
            pthread_mutex_lock(&c->state_lock);
            c->payment_done = 1;
            pthread_cond_signal(&c->cv_wait);
            pthread_mutex_unlock(&c->state_lock);

            // release register
            pthread_mutex_lock(&g_bakery.lock);
            g_bakery.register_busy = 0;
            pthread_cond_signal(&g_bakery.cv_register_free);
        
        } 
        // priority 2: bake cake (up to 4 concurrent)
        else if (!isQueueEmpty(g_bakery.baking_queue) && g_bakery.available_chefs > 0) {
            g_bakery.available_chefs--;
            c = dequeue(g_bakery.baking_queue);

            pthread_mutex_unlock(&g_bakery.lock);

            // bake cake (2 seconds)
            char action_msg[100];
            snprintf(action_msg, 100, "bakes for Customer %d", c->id);
            print_action(id, "Chef", action_msg);
            sleep(2);

            // signal customer cake ready
            pthread_mutex_lock(&c->state_lock);
            c->cake_ready = 1;
            pthread_cond_signal(&c->cv_wait);
            pthread_mutex_unlock(&c->state_lock);

            // release chef slot
            pthread_mutex_lock(&g_bakery.lock);
            g_bakery.available_chefs++;
            pthread_cond_broadcast(&g_bakery.cv_chef_task);
        }
        
        pthread_mutex_unlock(&g_bakery.lock);
    }
    
    return NULL;
}
