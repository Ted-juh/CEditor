#pragma once
#include <string>

// ported: the old file also walked the old framework's parameter tree (collectGroups) for the
// worker, and describeParameters read the plug-in's own parameter ID from the old framework's
// hosted-parameter class. The rack's parameter (cr::Parameter) has neither, so a parameter that
// knows them says so by deriving from these too, as the worker proxy's RemoteParameter did from
// HostedParameterGroup. The tree walk is the worker port's, beside the plug-in it reads.

namespace conspire::host
{
struct HostedParameterGroup
{
    virtual ~HostedParameterGroup() = default;
    virtual std::string groupPath() const = 0;
};

/** ported: what the old framework's hosted parameter added to a plain one: the plug-in's own
    parameter ID, and the two flags describeParameters copies into a descriptor. */
struct HostedParameter
{
    virtual ~HostedParameter() = default;
    virtual std::string getParameterID() const = 0;
    virtual bool isAutomatable() const { return true; }
    virtual bool isMetaParameter() const { return false; }
};

}
