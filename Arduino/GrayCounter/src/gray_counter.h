#include "iotsa.h"
#include "iotsaApi.h"

class IotsaGraycounterMod : public IotsaModule {
public:
    using IotsaModule::IotsaModule;
    void setup() override;
    void lateSetup() override;
    void loop() override;
    String info() override;
protected:
    void configLoad() override;
    void configSave() override;
    void putHandler(IotsaApiContext& ctx) override;
    void getHandler(IotsaApiContext& ctx) override;
#ifdef IOTSA_WITH_WEB
    String webTitle() override { return "Graycounter configuration"; }
    void formHandler_args(IotsaWebContext& ctx) override;
    void formHandler_fields(IotsaWebContext& ctx) override;
#endif
private:
    void update_vars();
    void keep_awake();
};
