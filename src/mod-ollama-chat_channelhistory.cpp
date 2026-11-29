#include "mod-ollama-chat_channelhistory.h"
#include "mod-ollama-chat-utilities.h"
#include "Common.h"

void ChannelHistoryMgr::saveMessage(uint32 key, const std::string& sender, const std::string& msg)
{
    if (g_MaxConversationHistory == 0)
        return;

    auto& msgs = _channelHistoryMap[key];
    while (msgs.size() >= g_MaxConversationHistory)
        msgs.pop_front();

    msgs.push_back(ChannelMessage{sender, msg});
}

std::vector<ChannelMessage> ChannelHistoryMgr::getMessages(uint32 key) const
{
    std::vector<ChannelMessage> result;
    auto it = _channelHistoryMap.find(key);
    if (it != _channelHistoryMap.end())
        result.assign(it->second.begin(), it->second.end());
    return result;
}

std::string ChannelHistoryMgr::getMessagesAsPrompt(uint32 key) const
{
    std::string output;
    auto it = _channelHistoryMap.find(key);
    if (it != _channelHistoryMap.end() && !it->second.empty())
    {
        output += SafeFormat(g_RandomChatterPromptHistoryTemplate,
            fmt::arg("channel_name", getChannelName())
        ) + "\n";
        for (const auto& msg : it->second)
        {
            output += SafeFormat(g_RandomChatterPromptHistoryLineTemplate,
                fmt::arg("player_name", msg.sender),
                fmt::arg("message", msg.text)
            ) + "\n";
        }
        if (!output.empty() && output.back() == '\n')
            output.pop_back();
    }
    return output;
}
