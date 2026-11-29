#include "mod-ollama-chat-utilities.h"
#include "mod-ollama-chat_dispatch.h"
#include "mod-ollama-chat_world.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Guild.h"
#include "Channel.h"
#include "ChannelMgr.h"
#include "DBCStores.h"
#include "ObjectAccessor.h"
#include "World.h"

namespace botPlayerUtilities
{
    bool IsPlayerInGeneralChannel(Player* realPlayer)
    {
        if (!realPlayer || !realPlayer->IsInWorld())
            return false;

        ChannelMgr* cMgr = ChannelMgr::forTeam(realPlayer->GetTeamId());
        if (!cMgr)
            return false;

        AreaTableEntry const* current_zone = sAreaTableStore.LookupEntry(realPlayer->GetZoneId());
        if (!current_zone)
            return false;

        std::string localizedAreaName = current_zone->area_name[sWorld->GetDefaultDbcLocale()];
        if (localizedAreaName.empty())
            localizedAreaName = current_zone->area_name[LOCALE_enUS];

        if (localizedAreaName.empty())
            return false;

        for (auto const& [key, channel] : cMgr->GetChannels())
        {
            if (!channel)
                continue;
            if (channel->GetChannelId() != ChatChannelId::GENERAL)
                continue;
            if (channel->GetName().empty())
                continue;
            if (channel->GetName().find(localizedAreaName) == std::string::npos)
                continue;
            if (OllamaIsOnChannel(channel, realPlayer->GetGUID()))
                return true;
        }
        return false;
    }

    bool IsBotInSameGuildAsPlayer(Player* bot, Player* realPlayer)
    {
        if (!bot || !bot->IsInWorld() || !realPlayer || !realPlayer->IsInWorld())
            return false;

        if (!realPlayer->GetGuild() || !bot->GetGuild())
            return false;

        return realPlayer->GetGuild()->GetId() == bot->GetGuild()->GetId();
    }

    bool HasRealPlayerOnlineInGuild(Player* bot)
    {
        if (!bot || !bot->GetGuild())
            return false;

        Guild* guild = bot->GetGuild();
        for (auto const& pair : ObjectAccessor::GetPlayers())
        {
            Player* player = pair.second;
            if (!player || !player->IsInWorld())
                continue;

            if (OllamaIsBotPlayer(player))
                continue;

            if (player->GetGuild() && player->GetGuild()->GetId() == guild->GetId())
                return true;
        }
        return false;
    }

    bool IsBotInSameFactionAsPlayer(Player* bot, Player* realPlayer)
    {
        if (!bot || !realPlayer)
            return false;

        return realPlayer->GetTeamId() == bot->GetTeamId();
    }

    bool IsBotInSameZoneAsPlayer(Player* bot, Player* realPlayer)
    {
        if (!bot || !realPlayer)
            return false;

        Map* botMap = bot->GetMap();
        Map* playerMap = realPlayer->GetMap();
        if (!botMap || !playerMap)
            return false;

        if (realPlayer->GetMapId() != bot->GetMapId())
            return false;

        if (realPlayer->GetZoneId() != bot->GetZoneId())
            return false;

        return true;
    }
}
