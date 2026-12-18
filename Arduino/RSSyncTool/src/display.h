#pragma once
#include "iotsa.h"

class DisplayInterface {
public:
    virtual void display(const char *syncsource, float fps_in, float fps_out, int divider) = 0;
};

class DisplayMod : public IotsaBaseModule, public DisplayInterface {
public:
    using IotsaBaseModule::IotsaBaseModule;
    void setup() override;
    void loop() override;
    String info() override { return "";};
    virtual void display(const char *syncsource, float fps_in, float fps_out, int divider) override;
protected:
//    void configLoad() override;
//    void configSave() override;
private:
//    void handler();
//    void update_vars();
};
