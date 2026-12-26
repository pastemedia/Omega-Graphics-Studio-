// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace omega::ui::typing {
// One spelling per row. Comma-separated Roman aliases, Unicode word, then
// optional frequent followers identified by their first Roman alias.
inline constexpr const char* words[] = {
R"words(
meitei,meetei ꯃꯩꯇꯩ mayek lon
mitei,meitei ꯃꯤꯇꯩ mayek
mayek ꯃꯌꯦꯛ
manipur,manipoor ꯃꯅꯤꯄꯨꯔ
manipuri ꯃꯅꯤꯄꯨꯔꯤ
meiteilon,meeteilon ꯃꯩꯇꯩꯂꯣꯟ
lon ꯂꯣꯟ
imphal,imphaal ꯏꯝꯐꯥꯜ
loktak,loktaak ꯂꯣꯛꯇꯥꯛ pat
pat ꯄꯥꯠ
leipak,leipaak ꯂꯩꯄꯥꯛ
eigi,aigi ꯑꯩꯒꯤ ming ima leipak
ei,ai ꯑꯩ
eina,aina ꯑꯩꯅ nangbu
eikhoigi ꯑꯩꯈꯣꯏꯒꯤ leipak
eikhoi,eikhoy ꯑꯩꯈꯣꯏ
nang ꯅꯪ
nanggi ꯅꯪꯒꯤ ming
nangbu ꯅꯪꯕꯨ nungshi
nahak ꯅꯍꯥꯛ
nahakki ꯅꯍꯥꯛꯀꯤ ming
ma ꯃ
magi ꯃꯒꯤ
makhoi ꯃꯈꯣꯏ
ming ꯃꯤꯡ
ima,emaa ꯏꯃ keithel
ipa ꯏꯄ
mee,mi ꯃꯤ
miyam ꯃꯤꯌꯥꯝ
mising ꯃꯤꯁꯤꯡ
khurumjari,khurumjaree ꯈꯨꯔꯨꯝꯖꯔꯤ
thagatchari,thagatcharee ꯊꯥꯒꯠꯆꯔꯤ
yaiphare,yaifare ꯌꯥꯏꯐꯔꯦ
nungshi,nungsi ꯅꯨꯡꯁꯤ
nungshiba,nungsiba ꯅꯨꯡꯁꯤꯕ
phajaba,fajaba ꯐꯖꯕ
phajai ꯐꯖꯩ
phare ꯐꯔꯦ
houjik ꯍꯧꯖꯤꯛ
ngasi ꯉꯁꯤ
hayeng ꯍꯌꯦꯡ
ngarang ꯉꯔꯥꯡ
numit ꯅꯨꯃꯤꯠ
thaa ꯊꯥ
chahi ꯆꯍꯤ
nong ꯅꯣꯡ
ising,ishing ꯏꯁꯤꯡ
chak ꯆꯥꯛ
yum ꯌꯨꯝ
leikai ꯂꯩꯀꯥꯏ
lam ꯂꯝ
sangai ꯁꯉꯥꯏ
kangla ꯀꯪꯂꯥ
kangleipak ꯀꯪꯂꯩꯄꯥꯛ
yelhou ꯌꯦꯜꯍꯧ
lai ꯂꯥꯏ haraoba
haraoba ꯍꯔꯥꯎꯕ
cheiraoba ꯆꯩꯔꯥꯎꯕ
lairik ꯂꯥꯏꯔꯤꯛ
paoche ꯄꯥꯎꯆꯦ
pao,pau ꯄꯥꯎ
wareng ꯋꯥꯔꯦꯡ
wari ꯋꯥꯔꯤ
wahei ꯋꯥꯍꯩ
wahanthok ꯋꯥꯍꯟꯊꯣꯛ
saktam ꯁꯛꯇꯝ
shei,sei ꯁꯩ
ishei,isei ꯏꯁꯩ
nupi ꯅꯨꯄꯤ
nupa ꯅꯨꯄ
machanupa ꯃꯆꯥꯅꯨꯄ
macha ꯃꯆꯥ
machu ꯃꯆꯨ
kari ꯀꯔꯤ
kanano ꯀꯅꯥꯅꯣ
kadaida ꯀꯗꯥꯏꯗ
aduga ꯑꯗꯨꯒ
asi ꯑꯁꯤ
adu ꯑꯗꯨ
ama ꯑꯃ
ani ꯑꯅꯤ
ahum ꯑꯍꯨꯝ
mari ꯃꯔꯤ
manga ꯃꯉꯥ
matam ꯃꯇꯝ
thabak ꯊꯕꯛ
thouram ꯊꯧꯔꯝ
lup ꯂꯨꯞ
lambi ꯂꯝꯕꯤ
leipung ꯂꯩꯄꯨꯡ
yeng ꯌꯦꯡ
sing ꯁꯤꯡ
pukning ꯄꯨꯛꯅꯤꯡ
laikon ꯂꯥꯏꯀꯣꯟ
nangna ꯅꯪꯅ
na ꯅ
wangba ꯋꯥꯡꯕ
punsi ꯄꯨꯟꯁꯤ
malem ꯃꯥꯂꯦꯝ
mapan ꯃꯄꯥꯟ
makha ꯃꯈꯥ
khunai ꯈꯨꯅꯥꯏ
khunung ꯈꯨꯅꯨꯡ
leima ꯂꯩꯃ
ningthou ꯅꯤꯡꯊꯧ
thang ꯊꯥꯡ
pakhangba ꯄꯥꯈꯪꯕ
khong ꯈꯣꯡ
yathang ꯌꯥꯊꯪ
thangjing ꯊꯥꯡꯖꯤꯡ
sana ꯁꯅꯥ
yaoshang ꯌꯥꯎꯁꯪ
changba ꯆꯪꯕ
naharol ꯅꯍꯥꯔꯣꯜ
khongjom ꯈꯣꯡꯖꯣꯝ
thangta ꯊꯥꯡꯇ
moirang ꯃꯣꯏꯔꯥꯡ
thoubal ꯊꯧꯕꯥꯜ
kakching ꯀꯛꯆꯤꯡ
bazar ꯕꯖꯥꯔ
keithel ꯀꯩꯊꯦꯜ
khwairamband ꯈ꯭ꯋꯥꯏꯔꯝꯕꯟꯗ
nongmaiching ꯅꯣꯡꯃꯥꯏꯆꯤꯡ
ningthoukaba ꯅꯤꯡꯊꯧꯀꯥꯕ
leibak ꯂꯩꯕꯥꯛ
pung ꯄꯨꯡ
yek ꯌꯦꯛ
pena ꯄꯦꯅꯥ
shumang,sumang ꯁꯨꯃꯥꯡ lila
lila,leela ꯂꯤꯂꯥ
yong ꯌꯣꯡ
athouba ꯑꯊꯧꯕ
thuna ꯊꯨꯅ
nungai ꯅꯨꯡꯉꯥꯏ
mapung ꯃꯄꯨꯡ
mapham ꯃꯐꯝ
phibam ꯐꯤꯕꯝ
mangda ꯃꯥꯡꯗ
ahongba ꯑꯍꯣꯡꯕ
ningol ꯅꯤꯪꯉꯣꯜ chakkouba
chakkouba ꯆꯥꯛꯀꯧꯕ
imaa,ima ꯏꯃꯥ
laishram ꯂꯥꯏꯁ꯭ꯔꯝ
palem ꯄꯥꯂꯦꯝ
langol ꯂꯥꯡꯒꯣꯜ
lairikgi ꯂꯥꯏꯔꯤꯛꯀꯤ
lairiksing ꯂꯥꯏꯔꯤꯛꯁꯤꯡ
mayekki ꯃꯌꯦꯛꯀꯤ
meiteilongi ꯃꯩꯇꯩꯂꯣꯟꯒꯤ
manipurgi ꯃꯅꯤꯄꯨꯔꯒꯤ
imphalda ꯏꯝꯐꯥꯜꯗ
kanglada ꯀꯪꯂꯥꯗ
phanekki ꯐꯅꯦꯛꯀꯤ
loktakki ꯂꯣꯛꯇꯥꯛꯀꯤ
)words",
R"words(
bangla,baanglaa,bangala বাংলা bhasha boi
bangladesh বাংলাদেশ
bangali,bangalee বাঙালি
bhasha,bhasa ভাষা
bhalo,bhaalo,valo ভালো achi ache theko
bhalobasha,valobasha ভালোবাসা
bhalobashi,valobashi ভালোবাসি
bhalo ভাল
ami,aami আমি bangla bhalo tomake
amar,aamar আমার desh naam
amra আমরা
amader আমাদের desh
tumi তুমি kemon
tomar,tumar তোমার naam
tomake তোমাকে bhalobashi
apni আপনি kemon
apnar আপনার naam
apnader আপনাদের
tar তার
tara তারা
tader তাদের
se সে
ke কে
ki কি
kii,ki কী
kemon কেমন acho achen
kothay কোথায়
keno কেন
kokhon কখন
kivabe কিভাবে
koto কত
achi,achhi আছি
theko থেকো
acho,achho আছো
ache,achhe আছে
achen,achhen আছেন
hoy হয়
hobe হবে
holo হলো
korbo করব
kori করি
kore করে
korun করুন
chai চাই
pari পারি
jabo যাব
jani জানি
boli বলি
na না
ha হ্যাঁ
ei এই
oi ওই
ebong,ebang এবং
ar আর
jonno জন্য
sathe সাথে
theke থেকে
sob,shob সব
sobai,shobai সবাই
dhonnobad,dhanyabad,dhonnobaad ধন্যবাদ
nomoskar,namaskar নমস্কার
swagatam,swagatom,shagotom স্বাগতম
shubho,subho,shuvo শুভ jonmodin noboborsho sokal
shubhechha,shubheccha শুভেচ্ছা
jonmodin,janmadin জন্মদিন
noboborsho নববর্ষ
sokal,shokal সকাল
rat,raat রাত
din দিন
aj,aaj আজ
kal কাল
somoy,shomoy সময়
shondha সন্ধ্যা
notun নতুন boi
sundor সুন্দর
boi বই
golpo গল্প
kobita কবিতা
kobi কবি
lekhok লেখক
lekha লেখা
chobi ছবি
gaan গান
rong রং
shikkha,sikkha শিক্ষা
bidyaloy,vidyalaya বিদ্যালয়
shikkhok শিক্ষক
chhatro ছাত্র
porikkha পরীক্ষা
gyan,jnan জ্ঞান
khela খেলা
shohor শহর
gram গ্রাম
desh দেশ
bharat ভারত
kolkata,kolikata কলকাতা
dhaka ঢাকা
manipur মণিপুর
imphal ইম্ফল
akash,aakash আকাশ
mati মাটি
jol জল
pani পানি
cha চা
khabar খাবার
phul,ful ফুল
ma মা
baba বাবা
bondhu বন্ধু
bari,baari বাড়ি
naam,nam নাম
manush মানুষ
bhalobasa ভালবাসা
utsav,utshob উৎসব
anushthan,onusthan,anusthan অনুষ্ঠান
amontron আমন্ত্রণ
nimantran নিমন্ত্রণ
bibaho বিবাহ
tarikh তারিখ
sthan স্থান
mullo মূল্য
prokash প্রকাশ
songbad সংবাদ
kolom কলম
shokti শক্তি
gach গাছ
chithi চিঠি
bhat ভাত
prithibi পৃথিবী
nodi নদী
ekta একটা
akashbani আকাশবাণী
bazar বাজার
poribar পরিবার
priyo প্রিয়
bijoy বিজয়
shanti শান্তি
anondo আনন্দ
sanskriti সংস্কৃতি
poribesh পরিবেশ
boimela বইমেলা
mela মেলা
prothom প্রথম
ditiyo দ্বিতীয়
antorjatik আন্তর্জাতিক
matribhasha মাতৃভাষা
dibosh,divas দিবস
bishes,bishesh বিশেষ
prokashoni প্রকাশনী
protijogita প্রতিযোগিতা
songit,shongit সংগীত
shagot স্বাগত
banglay বাংলায়
onurodh অনুরোধ
sobar সবার
korchi করছি
sokalbela সকালবেলা
obhinondon অভিনন্দন
kintu কিন্তু
aajke আজকে
bhalobese ভালোবেসে
mon মন
bochor,bachor বছর
shomudro,somudro সমুদ্র
paakhi,pakhi পাখি
bipod বিপদ
bhashar ভাষার
gacher গাছের
durga দুর্গা puja
puja পূজা
pujo,puja পুজো
rup রূপ
dokan দোকান
ponno পণ্য
dam দাম
chhar ছাড়
ajker আজকের
shilpo শিল্প
shilpi শিল্পী
prochar প্রচার
biggapon বিজ্ঞাপন
onusthane অনুষ্ঠানে
prodorshoni প্রদর্শনী
probesh প্রবেশ
shommelon সম্মেলন
atithi অতিথি
prodhan প্রধান atithi
barta বার্তা
patrika,potrika পত্রিকা
agami আগামী
robibar রবিবার
sombar সোমবার
mongolbar মঙ্গলবার
budhbar বুধবার
brihoshpotibar বৃহস্পতিবার
shukrobar শুক্রবার
shonibar শনিবার
boishakh,baishakh বৈশাখ
shilpokola,shilpakala শিল্পকলা
poush পৌষ
falgun ফাল্গুন
utsober উৎসবের
alpona আলপনা
biyer বিয়ের nimantran
biye বিয়ে
chhapakhana,chapakhana ছাপাখানা
prokashok,prakashak প্রকাশক
jibon জীবন
kichu কিছু
mudron মুদ্রণ
sampadok,sompadok সম্পাদক
prochhod প্রচ্ছদ
songskoron সংস্করণ
mullyo,mulya মূল্য
prishtha পৃষ্ঠা
barshik,barshiki বার্ষিক
utsab,utsob উৎসব
bibaher বিবাহের
otithi অতিথি
shondhya সন্ধ্যা
nibedon নিবেদন
sador সাদর
boier বইয়ের
)words",
R"words(
hindi,hindii हिन्दी bhasha
hindi हिंदी
hindustan हिन्दुस्तान
namaste नमस्ते dosto
namaskar नमस्कार
dhanyavad,dhanyavaad,dhanyawad धन्यवाद
bharat,bhaarat भारत mata
bharatiya,bhartiya भारतीय
bhasha,bhasa भाषा
aap आप kaise kaun
aapka,aapkaa आपका swagat naam
aapki आपकी
aapko आपको
aapke आपके
hum,ham हम
hamara हमारा desh
hamari हमारी
main,mai मैं hoon
mera मेरा naam
meri मेरी
mujhe मुझे
mujhko मुझको
tum तुम kaise
tumhara तुम्हारा
tumhe तुम्हें
vah,woh वह
yeh,yah यह
hai है
hain हैं
ho हो
hoon,hun हूँ
ka का
ki की
ki कि
ke के
ko को
se से
ne ने
mein,me में
par पर
aur और
bhi भी
ya या
ek एक
do दो
teen तीन
kya क्या
kyun,kyon क्यों
kab कब
kaise कैसे hain ho
kaisa कैसा
kaun कौन
kahan कहाँ
yahan यहाँ
wahan वहाँ
haan हाँ
nahi,nahin नहीं
theek,thik ठीक hai hoon
accha,achha अच्छा hai
achhi अच्छी
bahut बहुत bahut dhanyavad
kripya,kripaya कृपया
swagat,svagat स्वागत hai
shubh शुभ prabhat ratri vivah
shubham शुभम
prabhat प्रभात
ratri रात्रि
suprabhat सुप्रभात
subah सुबह
shaam शाम
aaj आज
kal कल
din दिन
samay समय
janmadin,janamdin जन्मदिन ki
badhai,badhaai बधाई
shubhkamnayen,shubhkamnaye,shubhkamnayein शुभकामनाएँ
naya नया saal
nav नव varsh
varsh वर्ष
saal साल
sundar सुंदर
pyaar,pyar प्यार
dost दोस्त
dosto दोस्तों
parivar परिवार
maa माँ
mata माता
pita पिता
ghar घर
naam नाम
desh देश
duniya दुनिया
shanti शांति
vidyalaya,vidyalay विद्यालय
vidyarthi विद्यार्थी
shiksha शिक्षा
shikshak शिक्षक
gyan,jnan ज्ञान
vigyan विज्ञान
pariksha परीक्षा
pustak पुस्तक
kitaab,kitab किताब
kahani कहानी
kavita कविता
kavi कवि
lekhak लेखक
samachar समाचार
rang रंग
chitra चित्र
kala कला
prakash प्रकाश
shree,shri श्री
krishna कृष्ण
ram राम
ganesh गणेश
delhi,dilli दिल्ली
mumbai मुंबई
manipur मणिपुर
imphal इंफाल
pani पानी
chai चाय
khana खाना
kaam काम
sath,saath साथ
liye लिए
kare करें
karo करो
karna करना
raha रहा
rahi रही
jankari जानकारी
samaj समाज
sanskriti संस्कृति
utsav उत्सव
karyakram कार्यक्रम
vivah विवाह
nimantran निमंत्रण
aamantran आमंत्रण
sthan स्थान
dinank दिनांक
pravesh प्रवेश
muly,mulya मूल्य
saathi साथी
vikas विकास
meetha मीठा
nadi नदी
suraj सूरज
samayik सामयिक
kalam कलम
shahar शहर
gaon गाँव
logo लोगों
sarkar सरकार
rajya राज्य
samiti समिति
samman सम्मान
aadar आदर
aadarniya आदरणीय
atithi अतिथि
mukhya मुख्य atithi
vishesh विशेष
mahotsav महोत्सव
aayojan आयोजन
pradarshani प्रदर्शनी
pustakalaya पुस्तकालय
samaroh समारोह
pratiyogita प्रतियोगिता
pratham प्रथम
dwitiya द्वितीय
vishva,vishw विश्व
matribhasha मातृभाषा
divas,diwas दिवस
sampark संपर्क
suchna,soochna सूचना
patra पत्र
nimantranpatra निमंत्रणपत्र
sangeet संगीत
bahar बाहर
manch मंच
seva सेवा
sadar सादर aamantran
aaiye आइए
padhai पढ़ाई
zaroor ज़रूर
khushi खुशी
priya प्रिय
anand आनंद
mahila महिला
bachche बच्चे
parikshan परीक्षण
kaali काली
prem प्रेम
jeevan,jivan जीवन
prerna,prerana प्रेरणा
madhur मधुर
sagar,saagar सागर
sapna सपना
neela नीला
manzil मंज़िल
utsaah,utsah उत्साह
tyohar त्योहार
diwali दिवाली
deepavali दीपावली
holi होली
parv पर्व
khush खुश
khushiyan खुशियाँ
aagman आगमन
dukan दुकान
vigyapan विज्ञापन
patrika पत्रिका
shubhkamna शुभकामना
nimantrit निमंत्रित
pradarshan प्रदर्शन
nagar नगर
ravivar रविवार
somvar सोमवार
mangalvar मंगलवार
budhvar बुधवार
guruvar गुरुवार
shukravar शुक्रवार
shanivar शनिवार
deepawali,dipavali दीपावली
rangoli रंगोली
deepotsav दीपोत्सव
utsavon उत्सवों
diya दीया
varshik वार्षिक samaroh
nishulk निःशुल्क
prakashan प्रकाशन
deshbhakti देशभक्ति
patang पतंग
bachpan बचपन
gaana गाना
jeevanbhar जीवनभर
prakashak प्रकाशक
sampadak संपादक
mudran मुद्रण
mudrak मुद्रक
sanskaran संस्करण
prishth पृष्ठ
moolya मूल्य
aavaran आवरण
pustakmela पुस्तकमेला
vivahik वैवाहिक
aamantrit आमंत्रित
saparivar सपरिवार
sandhya संध्या
hardik हार्दिक shubhkamnayen
sanskritik सांस्कृतिक
)words"
};
}
