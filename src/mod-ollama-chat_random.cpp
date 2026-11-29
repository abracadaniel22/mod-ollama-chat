#include "mod-ollama-chat_random.h"
#include "mod-ollama-chat_channelhistory.h"
#include "mod-ollama-chat_config.h"
#include "mod-ollama-chat_dispatch.h"
#include "mod-ollama-chat_governor.h"
#include "mod-ollama-chat_handler.h"
#include "mod-ollama-chat_personality.h"
#include "mod-ollama-chat_roleplay.h"
#include "mod-ollama-chat_sentiment.h"
#include "mod-ollama-chat_memory.h"
#include "mod-ollama-chat_topics.h"
#include "mod-ollama-chat_world.h"
#include "mod-ollama-chat_expression.h"
#include "mod-ollama-chat-utilities.h"

#include "Channel.h"
#include "ChannelMgr.h"
#include "Guild.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"

#include "AiFactory.h"
#include "PlayerbotAI.h"
#include "PlayerbotMgr.h"

#include <fmt/core.h>

#include <algorithm>
#include <ctime>
#include <mutex>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    std::mutex g_scheduleMutex;
    std::unordered_map<uint64_t, time_t> g_nextRandomChatTime;

    // urand takes uint32; container sizes are size_t.
    size_t PickIndex(size_t count)
    {
        if (count <= 1)
            return 0;
        return static_cast<size_t>(urand(0, static_cast<uint32>(count - 1)));
    }

    std::string BuildRandomChatterPrompt(Player* bot, const std::string& environmentInfo,
                                         const std::string& selectedChannel)
    {
        PlayerbotAI* botAI = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
        if (!botAI || !botAI->GetChatHelper())
            return "";

        const std::string personality       = GetBotPersonality(bot);
        const std::string personalityPrompt = GetPersonalityPromptAddition(personality);

        AreaTableEntry const* area = botAI->GetCurrentArea();
        AreaTableEntry const* zone = botAI->GetCurrentZone();

        std::string channelHistoryPrompt;
        if (selectedChannel == "Guild" && bot->GetGuild())
            channelHistoryPrompt = sGuildChannelHistoryMgr->getMessagesAsPrompt(bot->GetGuild()->GetId());
        else if (selectedChannel == "General")
            channelHistoryPrompt = sGeneralChannelHistoryMgr->getMessagesAsPrompt(bot->GetZoneId());

        std::string prompt = SafeFormat(
            g_RandomChatterPromptTemplate,
            fmt::arg("channel_name", selectedChannel),
            fmt::arg("bot_name", bot->GetName()),
            fmt::arg("bot_level", bot->GetLevel()),
            fmt::arg("bot_class", botAI->GetChatHelper()->FormatClass(bot->getClass())),
            fmt::arg("bot_race", botAI->GetChatHelper()->FormatRace(bot->getRace())),
            fmt::arg("bot_gender", bot->getGender() == 0 ? "Male" : "Female"),
            fmt::arg("bot_role", CleanRoleForPrompt(ChatHelper::FormatClass(bot, AiFactory::GetPlayerSpecTab(bot)))),
            fmt::arg("bot_faction", bot->GetTeamId() == TEAM_ALLIANCE ? "Alliance" : "Horde"),
            fmt::arg("bot_area", area ? PlayerbotAI::GetLocalizedAreaName(area) : ""),
            fmt::arg("bot_zone", zone ? PlayerbotAI::GetLocalizedAreaName(zone) : ""),
            fmt::arg("bot_map", OllamaContinentName(bot)),
            fmt::arg("bot_personality", personalityPrompt),
            fmt::arg("bot_personality_name", personality),
            fmt::arg("environment_info", environmentInfo),
            fmt::arg("channel_history", channelHistoryPrompt));

        // Statement or question. At roleplay strictness 2 the in-character
        // lists replace the shipped ones, which otherwise push bots toward
        // out-of-world player-forum talk.
        const std::vector<std::string>& statements =
            Roleplay_UseRoleplayVariations() ? g_RoleplayPromptVariations
                                             : g_RandomChatterPromptVariations;
        const std::vector<std::string>& questions =
            Roleplay_UseRoleplayVariations() ? g_RoleplayQuestionVariations
                                             : g_RandomChatterQuestionVariations;

        const bool haveStatements = !statements.empty();
        const bool haveQuestions  = !questions.empty();

        if (haveStatements && haveQuestions)
        {
            const std::vector<std::string>& list =
                (urand(0, 99) < g_RandomChatterQuestionChance) ? questions : statements;
            prompt += " " + list[PickIndex(list.size())];
        }
        else if (haveStatements)
        {
            prompt += " " + statements[PickIndex(statements.size())];
        }
        else if (haveQuestions)
        {
            prompt += " " + questions[PickIndex(questions.size())];
        }

        prompt += Memory_BuildPromptSection(bot, nullptr);
        prompt += Roleplay_BuildVoicePrompt(bot);
        prompt += Expression_BuildGesturePrompt();

        return prompt;
    }
}

// --------------------------------------------------------------------------

void OllamaRandomChatter_ForgetBot(ObjectGuid botGuid)
{
    std::lock_guard<std::mutex> lock(g_scheduleMutex);
    g_nextRandomChatTime.erase(botGuid.GetRawValue());
}

OllamaBotRandomChatter::OllamaBotRandomChatter() : WorldScript("OllamaBotRandomChatter") { }

void OllamaBotRandomChatter::OnUpdate(uint32 diff)
{
    if (!g_Enable)
        return;

    // The module's world tick. These run before any feature toggle can return
    // early, because pending replies still have to be delivered even when
    // random chatter itself is switched off.
    OllamaDispatch_Update(diff);

    static uint32 maintenanceTimer = 0;
    if (maintenanceTimer <= diff)
    {
        maintenanceTimer = 30000;
        Governor_Update();
        Topics_Update();
    }
    else
    {
        maintenanceTimer -= diff;
    }

    if (g_ConversationHistorySaveInterval > 0)
    {
        const time_t now = time(nullptr);
        if (difftime(now, g_LastHistorySaveTime) >= g_ConversationHistorySaveInterval * 60)
        {
            SaveBotConversationHistoryToDB();
            g_LastHistorySaveTime = now;
        }
    }

    if (g_MemoryEnable && g_MemorySaveInterval > 0)
    {
        const time_t now = time(nullptr);
        if (difftime(now, g_LastMemorySaveTime) >= g_MemorySaveInterval * 60)
        {
            Memory_SaveAll();
            g_LastMemorySaveTime = now;
        }
    }

    if (g_EnableSentimentTracking && g_SentimentSaveInterval > 0)
    {
        const time_t now = time(nullptr);
        if (difftime(now, g_LastSentimentSaveTime) >= g_SentimentSaveInterval * 60)
        {
            SaveBotPlayerSentimentsToDB();
            g_LastSentimentSaveTime = now;
        }
    }

    if (!g_EnableRandomChatter)
        return;

    static uint32 chatterTimer = 0;
    if (chatterTimer <= diff)
    {
        chatterTimer = urand(g_MinRandomInterval, g_MaxRandomInterval) * 1000;
        HandleRandomChatter();
    }
    else
    {
        chatterTimer -= diff;
    }
}

void OllamaBotRandomChatter::HandleRandomChatter()
{
    OllamaWorldSnapshot world;
    world.Build();

    if (world.Empty())
        return;   // nobody to talk to; do not burn LLM calls on an empty world

    auto const& allPlayers = ObjectAccessor::GetPlayers();

    const time_t now = time(nullptr);
    std::unordered_set<uint64_t> processedBotsThisTick;
    std::unordered_set<uint32_t> processedGuildIdsThisTick;
    std::unordered_set<uint32_t> processedZoneIdsThisTick;

    for (Player* realPlayer : world.realPlayers)
    {
        if (g_DebugEnabled)
            LOG_INFO("module.ollamachat", "[Ollama Chat] Starting random chatter for channels with player {}", realPlayer->GetName());

        struct BotChatEligibility
        {
            Player*  bot;
            bool     canBotChatInGeneral;
            bool     canBotChatInGuild;
            Channel* generalChannel;
        };

        std::vector<BotChatEligibility> botsInRange;
        const bool isRealPlayerInGeneralChannel =
            !g_DisableForCustomChannels && g_ChatterUseGeneralChannel &&
            botPlayerUtilities::IsPlayerInGeneralChannel(realPlayer);

        for (auto const& itr : allPlayers)
        {
            Player* bot = itr.second;
            if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
                continue;

            PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
            if (!ai || !ai->IsBotAI())
                continue;

            const uint64_t rawGuid = bot->GetGUID().GetRawValue();
            if (processedBotsThisTick.count(rawGuid))
                continue;

            if (!botPlayerUtilities::IsBotInSameFactionAsPlayer(bot, realPlayer))
                continue;

            bool canBotChatInGeneral =
                isRealPlayerInGeneralChannel && botPlayerUtilities::IsBotInSameZoneAsPlayer(bot, realPlayer);
            Channel* generalChannel = nullptr;
            if (canBotChatInGeneral)
            {
                generalChannel = OllamaResolveZoneChannel(bot, ChatChannelId::GENERAL);
                if (!generalChannel || !OllamaIsOnChannel(generalChannel, bot->GetGUID()))
                    canBotChatInGeneral = false;
            }

            const bool canBotChatInGuild =
                !g_DisableForGuild && g_EnableGuildRandomAmbientChatter &&
                botPlayerUtilities::IsBotInSameGuildAsPlayer(bot, realPlayer);

            if (!canBotChatInGeneral && !canBotChatInGuild)
                continue;

            botsInRange.push_back({ bot, canBotChatInGeneral, canBotChatInGuild, generalChannel });
        }

        if (g_DebugEnabled && botsInRange.empty())
        {
            LOG_INFO("module.ollamachat", "[Ollama Chat] No eligible bots in General or Guild channels with player {}", realPlayer->GetName());
        }

        std::shuffle(botsInRange.begin(), botsInRange.end(), std::mt19937(std::random_device()()));

        // Only one bot will post per channel per tick, so iterate until slots are filled.
        for (size_t i = 0; i < botsInRange.size(); ++i)
        {
            Player*  bot              = botsInRange[i].bot;
            bool     canChatToGeneral = botsInRange[i].canBotChatInGeneral;
            bool     canChatToGuild   = botsInRange[i].canBotChatInGuild;
            Channel* generalChannel   = botsInRange[i].generalChannel;

            if (canChatToGuild && (!bot->GetGuild() || processedGuildIdsThisTick.count(bot->GetGuild()->GetId())))
                canChatToGuild = false;

            if (canChatToGeneral && processedZoneIdsThisTick.count(bot->GetZoneId()))
                canChatToGeneral = false;

            if (!canChatToGeneral && !canChatToGuild)
                continue;

            if (g_DisableRepliesInCombat && bot->IsInCombat())
                continue;

            const uint64_t rawGuid = bot->GetGUID().GetRawValue();

            {
                std::lock_guard<std::mutex> lock(g_scheduleMutex);
                auto it = g_nextRandomChatTime.find(rawGuid);
                if (it != g_nextRandomChatTime.end() && now < it->second)
                    continue;
            }

            if (g_RandomChatterBotCommentChance == 0 || urand(0, 99) >= g_RandomChatterBotCommentChance)
                continue;

            std::vector<std::string> candidateChannels;
            if (canChatToGeneral)
                candidateChannels.push_back("General");
            if (canChatToGuild)
                candidateChannels.push_back("Guild");

            const std::string selectedChannel = candidateChannels[PickIndex(candidateChannels.size())];

            const ChatChannelSourceLocal source =
                (selectedChannel == "Guild") ? SRC_GUILD_LOCAL : SRC_GENERAL_LOCAL;
            const std::string channelName =
                (source == SRC_GENERAL_LOCAL && generalChannel) ? generalChannel->GetName() : std::string();
            const uint32_t channelId =
                (source == SRC_GENERAL_LOCAL && generalChannel) ? generalChannel->GetChannelId() : 0;

            const std::string scopeKey = Governor_MakeScopeKey(
                ChatChannelSourceLocalStr[source],
                channelId, channelName,
                source == SRC_GUILD_LOCAL ? bot->GetGuildId() : 0,
                bot->GetZoneId());

            if (!Governor_CanSend(bot->GetGUID(), scopeKey))
                continue;

            TopicPick topic = Topics_Pick(bot, world);
            std::string prompt = BuildRandomChatterPrompt(bot, topic.valid ? topic.text : "", selectedChannel);
            if (prompt.empty())
                continue;

            if (g_DebugEnabled)
                LOG_INFO("module.ollamachat", "[Ollama Chat] Bot {} will talk in {} channel", bot->GetName(), selectedChannel);

            OllamaChatRequest request;
            request.botGuid           = rawGuid;
            request.targetGuid        = 0;
            request.source            = source;
            request.channelName       = channelName;
            request.channelId         = channelId;
            request.chainDepth        = 0;
            request.scopeKey          = scopeKey;
            request.prompt            = std::move(prompt);
            request.botName           = bot->GetName();
            request.kind              = OllamaRequestKind::RandomChatter;
            request.triggerBotReplies = true;

            if (OllamaDispatch_Submit(std::move(request)))
            {
                if (topic.valid)
                    Topics_NoteUsed(bot->GetGUID(), topic.key);

                processedBotsThisTick.insert(rawGuid);
                if (selectedChannel == "Guild")
                    processedGuildIdsThisTick.insert(bot->GetGuild()->GetId());
                else if (selectedChannel == "General")
                    processedZoneIdsThisTick.insert(bot->GetZoneId());

                std::lock_guard<std::mutex> lock(g_scheduleMutex);
                g_nextRandomChatTime[rawGuid] = now + urand(g_MinRandomInterval, g_MaxRandomInterval);
            }
        }
    }

    if (g_DebugEnabled && !world.Empty() && processedGuildIdsThisTick.empty() && processedZoneIdsThisTick.empty())
    {
        LOG_INFO("module.ollamachat", "[Ollama Chat] No bot talked this round");
    }
}
