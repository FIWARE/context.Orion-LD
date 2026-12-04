/*
*
* Copyright 2026 FIWARE Foundation e.V.
*
* This file is part of Orion-LD Context Broker.
*
* Orion-LD Context Broker is free software: you can redistribute it and/or
* modify it under the terms of the GNU Affero General Public License as
* published by the Free Software Foundation, either version 3 of the
* License, or (at your option) any later version.
*
* Orion-LD Context Broker is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero
* General Public License for more details.
*
* You should have received a copy of the GNU Affero General Public License
* along with Orion-LD Context Broker. If not, see http://www.gnu.org/licenses/.
*
* For those usages not covered by this license please contact with
* orionld at fiware dot org
*
* Author: Ken Zangelin
*/
#include <unistd.h>                                              // NULL

extern "C"
{
#include "kjson/KjNode.h"                                        // KjNode
}

#include "orionld/types/OrionldContext.h"                        // OrionldContext
#include "orionld/context/orionldContextItemAliasLookup.h"       // orionldContextItemAliasLookup
#include "orionld/context/orionldVocabCompact.h"                 // Own interface



// -----------------------------------------------------------------------------
//
// orionldVocabCompact - compact the value of a VocabProperty (a string or an array of strings)
//
void orionldVocabCompact(KjNode* vocabP, OrionldContext* contextP)
{
  if (vocabP->type == KjString)
    vocabP->value.s = orionldContextItemAliasLookup(contextP, vocabP->value.s, NULL, NULL);
  else if (vocabP->type == KjArray)
  {
    for (KjNode* wordP = vocabP->value.firstChildP; wordP != NULL; wordP = wordP->next)
    {
      if (wordP->type == KjString)
        wordP->value.s = orionldContextItemAliasLookup(contextP, wordP->value.s, NULL, NULL);
    }
  }
}
