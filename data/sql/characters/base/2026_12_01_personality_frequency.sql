-- Add frequency column to personality templates for weighted distribution
ALTER TABLE `mod_ollama_chat_personality_templates`
ADD COLUMN `frequency` ENUM('common', 'uncommon', 'rare') NOT NULL DEFAULT 'common' AFTER `manual_only`;

-- All existing personalities start in the common frequency
UPDATE `mod_ollama_chat_personality_templates` SET `frequency` = 'common' WHERE `frequency` IS NULL;
