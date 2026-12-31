// SPDX-License-Identifier: Apache-2.0
#include "migration_consumer_machine.hpp"
int main(){cx::Machine target;target.id="linux-x64";cx::migration::ConsumerMachine owner;owner.select(target);return owner.selected()?42:1;}
