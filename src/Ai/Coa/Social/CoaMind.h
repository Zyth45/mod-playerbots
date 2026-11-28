/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

// IA MIND+ (3.4, AiPlayerbot.CoaMind.Enable, 0 by default): a random bot whispered by a real player answers in
// character through the server owner's own Ollama (AiPlayerbot.CoaMind.Url), with what the game says of the bot and
// 30 days of memory of that player (playerbots_coa_mind_memory). The network runs on CoaMind's worker only: the
// world thread queues a job and, at a later update, whispers the answer through CoA Live. A deadline, a full queue
// or a line the filter refuses falls back on the bank's answer: a bot is never silent and never slow.
// Off, or with no model set, nothing is called and nothing costs.

#ifndef PLAYERBOTS_COAMIND_H
#define PLAYERBOTS_COAMIND_H

void AddSC_coa_mind();

#endif
