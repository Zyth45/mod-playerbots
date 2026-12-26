### Saving settings no longer freezes the world for the auction house
Each ".reload config" rebuilt the whole list of items the auction house bot can sell, which held the world for six to seven seconds on my test server. I now rebuild it only when a setting of the auction house changed. ".ahbot reload" still rebuilds it every time.
