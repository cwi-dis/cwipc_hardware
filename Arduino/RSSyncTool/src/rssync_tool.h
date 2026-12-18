#pragma once
#include "iotsa.h"
#include "iotsaApi.h"
#include "display.h"

class IotsaRSSyncToolMod : public IotsaModule {
public:
    IotsaRSSyncToolMod(IotsaApplication &_app, DisplayInterface& _display)
    : IotsaModule(_app),
      display(_display)
    {}
    void setup() override;
    void lateSetup() override;
    void loop() override;
    String info() override;
protected:
    DisplayInterface& display;
    void configLoad() override;
    void configSave() override;
    void putHandler(IotsaApiContext& ctx) override;
    void getHandler(IotsaApiContext& ctx) override;
#ifdef IOTSA_WITH_WEB
    String webTitle() override { return "Sync generator configuration"; }
    void formHandler_args(IotsaWebContext& ctx) override;
    void formHandler_fields(IotsaWebContext& ctx) override;
#endif
private:
    void update_vars();
};
