### IA MIND+: a line never waits longer than the timeout
`AiPlayerbot.CoaMind.TimeoutMs` now counts the wait in the queue. A line that waited half of it behind slower ones, or behind the model's loading, gets the bank's answer at once; nine lines sent to a mute Ollama waited up to 54 seconds, now 6 at most.
