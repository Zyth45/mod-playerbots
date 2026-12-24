/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_EVENTGATE_H
#define PLAYERBOTS_EVENTGATE_H

// 3.7.0: a trigger that only fires on a chat command or a packet (ChatCommandTrigger, WorldPacketTrigger), more than a
// hundred per bot. While nothing has come, the engine does not check it. What arrives raises the flag itself, so an order
// is seen at the next pass, as before.
struct EventGate
{
    bool driven = false;   // fires on what arrives, on nothing else
    bool pending = false;  // something has arrived, not read yet

    void Arrive() { pending = true; }
    void Clear() { pending = false; }
    bool Waits() const { return driven && !pending; }
};

#endif
