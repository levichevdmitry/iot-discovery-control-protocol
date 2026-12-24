#if !defined(ARDUINO_ARCH_ESP8266)
#include "internal/platform/ExecutionRunner.hpp"
#include <atomic>
#include <chrono>
#ifndef ESP_PLATFORM
#include <thread>
#else
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif
namespace idcp {
struct ExecutionRunner::Impl {
    std::atomic<bool> running{false};
    std::function<void()> step;
#ifdef ESP_PLATFORM
    std::atomic<TaskHandle_t> task{nullptr};
    static void entry(void* arg) {
        auto* self=static_cast<Impl*>(arg);
        while(self->running){self->step();vTaskDelay(pdMS_TO_TICKS(10));}
        self->task=nullptr;vTaskDelete(nullptr);
    }
#else
    std::thread worker;
#endif
};
ExecutionRunner::ExecutionRunner():p_(new Impl){}
ExecutionRunner::~ExecutionRunner(){stop();}
bool ExecutionRunner::start(std::function<void()> step,uint32_t stackSize,uint8_t priority){
    if(p_->running)return false;
    p_->step=std::move(step);p_->running=true;
#ifdef ESP_PLATFORM
    TaskHandle_t task=nullptr;
    if(xTaskCreate(&Impl::entry,"idcp",stackSize,p_.get(),priority,&task)!=pdPASS){p_->running=false;return false;}
    p_->task=task;
#else
    (void)stackSize;(void)priority;
    p_->worker=std::thread([this]{while(p_->running){p_->step();std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
#endif
    return true;
}
void ExecutionRunner::stop(){
    p_->running=false;
#ifdef ESP_PLATFORM
    while(p_->task!=nullptr)vTaskDelay(pdMS_TO_TICKS(1));
#else
    if(p_->worker.joinable())p_->worker.join();
#endif
}
}

#endif // !ARDUINO_ARCH_ESP8266
