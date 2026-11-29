#ifndef MOD_OLLAMA_CHAT_CHANNELHISTORY_H
#define MOD_OLLAMA_CHAT_CHANNELHISTORY_H

#include "Common.h"
#include "mod-ollama-chat_config.h"
#include <map>
#include <list>
#include <string>
#include <vector>

struct ChannelMessage
{
    std::string sender;
    std::string text;
};

class ChannelHistoryMgr
{
public:
    virtual ~ChannelHistoryMgr() = default;

    void saveMessage(uint32 key, const std::string& sender, const std::string& msg);
    std::vector<ChannelMessage> getMessages(uint32 key) const;
    std::string getMessagesAsPrompt(uint32 key) const;

private:
    std::map<uint32, std::list<ChannelMessage>> _channelHistoryMap;
    virtual std::string getChannelName() const = 0;
};

class GeneralChannelHistoryMgr : public ChannelHistoryMgr
{
public:
    static GeneralChannelHistoryMgr* instance()
    {
        static GeneralChannelHistoryMgr instance;
        return &instance;
    }
private:
    std::string getChannelName() const override { return "General"; }
};

class GuildChannelHistoryMgr : public ChannelHistoryMgr
{
public:
    static GuildChannelHistoryMgr* instance()
    {
        static GuildChannelHistoryMgr instance;
        return &instance;
    }
private:
    std::string getChannelName() const override { return "Guild"; }
};

#define sGeneralChannelHistoryMgr GeneralChannelHistoryMgr::instance()
#define sGuildChannelHistoryMgr GuildChannelHistoryMgr::instance()

#endif // MOD_OLLAMA_CHAT_CHANNELHISTORY_H
