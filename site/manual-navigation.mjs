// SPDX-License-Identifier: Apache-2.0
// The static renderer has one canonical English route and one zh-CN route.
// Do not let the position of a locale in Mintlify's authoring JSON select it.
export function manualLanguages(config) {
  const languages=config?.navigation?.languages
  if(!Array.isArray(languages))throw Error("Missing manual navigation languages")
  const byLanguage=new Map()
  const idsByLanguage=new Map()
  for(const language of languages) {
    const locale=language?.language
    if(locale!=="en"&&locale!=="zh-CN")throw Error("Unsupported manual locale")
    if(byLanguage.has(locale))throw Error("Duplicate manual locale "+locale)
    if(!Array.isArray(language.groups))throw Error("Missing manual groups "+locale)
    const zh=locale==="zh-CN"
    const ids=new Set()
    for(const group of language.groups) {
      if(typeof group?.group!=="string" || !group.group || !Array.isArray(group.pages))
        throw Error("Invalid manual group "+locale)
      for(const file of group.pages) {
        if(typeof file!=="string" || !(zh?/^zh\/[a-z0-9-]+$/:/^[a-z0-9-]+$/).test(file))
          throw Error("Manual page prefix disagrees with locale "+locale)
        const id=file.split("/").at(-1)
        if(ids.has(id))throw Error("Duplicate manual page "+locale+"/"+id)
        ids.add(id)
      }
    }
    if(!ids.has("index"))throw Error("Missing manual index "+locale)
    byLanguage.set(locale,language)
    idsByLanguage.set(locale,ids)
  }
  if(!byLanguage.has("en")||!byLanguage.has("zh-CN"))throw Error("Missing bilingual manual locale")
  const en=idsByLanguage.get("en"),zh=idsByLanguage.get("zh-CN")
  for(const [ids,other,locale] of [[en,zh,"zh-CN"],[zh,en,"en"]])
    for(const id of ids)if(!other.has(id))throw Error("Missing translated manual page "+locale+"/"+id)
  return [byLanguage.get("en"),byLanguage.get("zh-CN")]
}
