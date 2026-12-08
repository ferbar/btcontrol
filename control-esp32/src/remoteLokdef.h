#include "lokdef.h"

extern bool refreshLokdef;

std::vector<lokdef_t> initLokdef(const FBTCtlMessage &reply);
void initLokdefFunctions(std::vector<lokdef_t> &lokdef, int loknum, const FBTCtlMessage &reply);
