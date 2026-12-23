/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_TRIGGER_H
#define PLAYERBOTS_TRIGGER_H

#include "Action.h"
#include <memory>

class PlayerbotAI;
class Unit;

class Trigger : public AiNamedObject
{
public:
    Trigger(
        PlayerbotAI* botAI,
        const std::string name = "trigger",
        int32_t checkInterval = 1
    );

    virtual ~Trigger() {}

    virtual Event Check();
    virtual void ExternalEvent([[maybe_unused]] std::string const param, [[maybe_unused]] Player* owner = nullptr) {}
    virtual void ExternalEvent([[maybe_unused]] WorldPacket& packet, [[maybe_unused]] Player* owner = nullptr) {}
    virtual bool IsActive() { return false; }
    virtual bool IsBuffTrigger() { return false; }
    virtual bool IsDebuffTrigger() { return false; }
    virtual std::vector<NextAction> getHandlers() { return {}; }
    void Update() {}
    virtual void Reset() {}
    virtual Unit* GetTarget();
    virtual Value<Unit*>* GetTargetValue();
    virtual std::string const GetTargetName() { return "self target"; }

    bool needCheck(uint32 now);

    // CoA World (SlowIdleTriggers, Engine::ProcessTriggers): last check while slowed.
    uint32_t coaSlowCheckedAt = 0;

    // 3.7.0: a trigger that only fires on a chat command or a packet (ChatCommandTrigger, WorldPacketTrigger), more than
    // a hundred per bot. While nothing has come, the engine does not check it. ExternalEvent sets the flag itself, so an
    // order is seen at the next pass, as before.
    bool WaitsForEvent() const { return eventDriven && !eventPending; }
    bool HasPendingEvent() const { return eventPending; }

protected:
    bool eventDriven = false;
    bool eventPending = false;
    int32_t checkInterval;
    uint32_t lastCheckTime;
};

class TriggerNode
{
public:
    TriggerNode(
        std::string const& name,
        std::vector<NextAction> handlers = {}
    ) :
    trigger(nullptr),
    definition(GetDefinition(name, std::move(handlers)))
    {}

    Trigger* getTrigger() { return trigger; }
    void setTrigger(Trigger* trigger) { this->trigger = trigger; }
    bool unknownName = false;  // no context creates it: not looked for again
    const std::string getName() { return definition->name; }

    std::vector<NextAction> getHandlers()
    {
        std::vector<NextAction> result = definition->handlers;

        if (trigger != nullptr)
        {
            std::vector<NextAction> extra = trigger->getHandlers();
            result.insert(result.end(), extra.begin(), extra.end());
        }

        return result;
    }

    float getFirstRelevance()
    {
        if (!definition->handlers.empty())
            return definition->handlers[0].getRelevance();

        return -1;
    }

private:
    struct Definition
    {
        std::string name;
        std::vector<NextAction> handlers;
        bool operator==(Definition const&) const = default;
    };
    static std::shared_ptr<Definition const> GetDefinition(std::string const& name, std::vector<NextAction> handlers);
    Trigger* trigger;
    std::shared_ptr<Definition const> definition;
};

#endif
